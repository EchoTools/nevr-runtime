package devauth

import (
	"bufio"
	"context"
	"crypto/sha1"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

// fakePage is a browser's devtools endpoint with one signed-in /device page: four boxes, a button disabled until they
// are full, and a verdict line after the click. It records every method it was called with.
type fakePage struct {
	boxes     int
	focus     int
	typed     []string
	clicked   bool
	verdict   string
	methods   []string
	tabURL    string
	tabType   string
	stuck     bool     // the button stays disabled whatever is typed
	badAccept bool     // the websocket upgrade answers with a wrong Sec-WebSocket-Accept
	onType    func()   // called after each typed character
	onClick   func()   // called when the button is clicked
	quirk     string   // how the first devtools call is answered instead of normally (the quirk constants)
	paths     []string // every http request the endpoint served, "METHOD path", in order; the websocket is "WS /page"
	closed    bool     // the new tab was closed with GET /json/close/<its id>
	loadAfter int      // the number of box counts answered 0 before the page has loaded its four boxes
	newStatus int      // a non-zero status the new-tab request is answered with instead of the tab
	badID     string   // an id the browser gives the new tab instead of newTabID
	closeCode int      // a non-zero status the close request is answered with
	noWS      bool     // the new tab is answered without a debugger address
	onLoad    func()   // called each time a count of the boxes is answered 0 while the page is loading
	onNew     func()   // called when the new-tab request arrives, before it is answered
	wsPath    string   // a debugger path the new tab is answered with instead of /devtools/page/<its id>
	wsScheme  string   // a debugger scheme the new tab is answered with instead of ws
}

// newTabID is the id the fake gives the tab it opens.
const newTabID = "TAB-1"

func (p *fakePage) eval(expr string) any {
	switch {
	case strings.Contains(expr, ".length"):
		if p.loadAfter > 0 {
			p.loadAfter--
			if p.onLoad != nil {
				p.onLoad()
			}
			return 0
		}
		return p.boxes
	case strings.Contains(expr, ".focus()"):
		fmt.Sscanf(expr[strings.Index(expr, "[")+1:], "%d", &p.focus)
		return nil
	case strings.Contains(expr, ".map(b=>b.disabled)"):
		return []bool{p.stuck || len(p.typed) < CodeLen}
	case strings.Contains(expr, ".click()"):
		p.clicked = true
		if p.onClick != nil {
			p.onClick()
		}
		return nil
	case strings.Contains(expr, "innerText.split"):
		if !p.clicked {
			return []string{}
		}
		return []string{"Authorize Device", p.verdict}
	}
	return nil
}

func (p *fakePage) serve(t *testing.T) *httptest.Server {
	var srv *httptest.Server
	srv = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch {
		case r.URL.Path == "/json/list" || r.URL.Path == "/json" || r.URL.Path == "/json/version":
			// The owner's other tabs are not read: no call may list or probe them.
			p.paths = append(p.paths, r.Method+" "+r.URL.Path)
			t.Errorf("the browser's tabs were listed or probed: %s %s", r.Method, r.URL.Path)
			http.NotFound(w, r)
			return
		case r.URL.Path == "/json/new":
			p.paths = append(p.paths, r.Method+" "+r.URL.Path+"?"+r.URL.RawQuery)
			if r.Method != http.MethodPut { // a Chromium-family browser refuses any other method
				http.Error(w, "use PUT", http.StatusMethodNotAllowed)
				return
			}
			if p.onNew != nil {
				p.onNew()
			}
			if p.newStatus != 0 {
				http.Error(w, "no", p.newStatus)
				return
			}
			typ := p.tabType
			if typ == "" {
				typ = "page"
			}
			id := newTabID
			if p.badID != "" {
				id = p.badID
			}
			wsPath := "/devtools/page/" + id
			if p.wsPath != "" {
				wsPath = p.wsPath
			}
			scheme := "ws"
			if p.wsScheme != "" {
				scheme = p.wsScheme
			}
			ws := scheme + "://" + srv.Listener.Addr().String() + wsPath
			if p.noWS {
				ws = ""
			}
			json.NewEncoder(w).Encode(map[string]string{"id": id, "type": typ, "url": p.tabURL, "webSocketDebuggerUrl": ws})
			return
		case strings.HasPrefix(r.URL.Path, "/json/close/"):
			p.paths = append(p.paths, r.Method+" "+r.URL.Path)
			if p.closeCode != 0 {
				http.Error(w, "no", p.closeCode)
				return
			}
			p.closed = r.Method == http.MethodGet && r.URL.Path == "/json/close/"+newTabID
			fmt.Fprint(w, "Target is closing")
			return
		case !strings.HasPrefix(r.URL.Path, "/devtools/page/"):
			t.Errorf("a tab other than the one just opened was reached: %s", r.URL.Path)
			http.NotFound(w, r)
			return
		}
		p.paths = append(p.paths, "WS /page")
		h := sha1.Sum([]byte(r.Header.Get("Sec-WebSocket-Key") + wsGUID))
		c, rw, _ := w.(http.Hijacker).Hijack()
		defer c.Close()
		accept := base64.StdEncoding.EncodeToString(h[:])
		if p.badAccept {
			accept = "AAAAAAAAAAAAAAAAAAAAAAAAAAA="
		}
		fmt.Fprintf(rw, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", accept)
		rw.Flush()
		for {
			msg, err := readClientFrame(rw.Reader)
			if err != nil {
				return
			}
			var req struct {
				ID     int            `json:"id"`
				Method string         `json:"method"`
				Params map[string]any `json:"params"`
			}
			json.Unmarshal(msg, &req)
			p.methods = append(p.methods, req.Method)
			var val any
			switch req.Method {
			case "Runtime.evaluate":
				val = p.eval(req.Params["expression"].(string))
			case "Input.insertText":
				p.typed = append(p.typed, req.Params["text"].(string))
				if p.onType != nil {
					p.onType()
				}
			}
			if p.quirk != "" {
				switch p.quirk {
				case quirkError:
					writeServerFrame(c, map[string]any{"id": req.ID, "error": map[string]any{"code": quirkErrorCode}})
				case quirkThrow:
					writeServerFrame(c, map[string]any{"id": req.ID, "result": map[string]any{"exceptionDetails": map[string]any{"text": "boom"}}})
				case quirkClose:
					c.Write([]byte{finBit | opClose, 0})
				case quirkPing:
					c.Write([]byte{finBit | opPing, 0})
				case quirkFragment:
					c.Write([]byte{opText, 1, 'x'})
				case quirkMasked:
					c.Write([]byte{finBit | opText, maskBit | 1, 0, 0, 0, 0, 'x'})
				}
				return
			}
			writeServerFrame(c, map[string]any{"method": "Page.noise"}) // an event between calls
			writeServerFrame(c, map[string]any{"id": req.ID, "result": map[string]any{"result": map[string]any{"value": val}}})
		}
	}))
	t.Cleanup(srv.Close)
	return srv
}

func readClientFrame(r *bufio.Reader) ([]byte, error) {
	var h [2]byte
	if _, err := io.ReadFull(r, h[:]); err != nil {
		return nil, err
	}
	n := int(h[1] &^ maskBit)
	if n == len16Marker {
		var b [2]byte
		io.ReadFull(r, b[:])
		n = int(binary.BigEndian.Uint16(b[:]))
	}
	if h[1]&maskBit == 0 {
		return nil, fmt.Errorf("client frame not masked")
	}
	mask := make([]byte, maskLen)
	io.ReadFull(r, mask)
	p := make([]byte, n)
	if _, err := io.ReadFull(r, p); err != nil {
		return nil, err
	}
	for i := range p {
		p[i] ^= mask[i%maskLen]
	}
	return p, nil
}

func writeServerFrame(c net.Conn, v any) {
	b, _ := json.Marshal(v)
	hdr := []byte{finBit | opText}
	if len(b) <= len7Max {
		hdr = append(hdr, byte(len(b)))
	} else {
		hdr = append(hdr, len16Marker, byte(len(b)>>8), byte(len(b)))
	}
	c.Write(append(hdr, b...))
}

const (
	quirkError     = "error"    // a devtools error reply
	quirkThrow     = "throw"    // a reply with exceptionDetails
	quirkClose     = "close"    // a websocket close frame
	quirkPing      = "ping"     // a frame that is not text
	quirkMasked    = "masked"   // a server frame with the mask bit set
	quirkFragment  = "fragment" // a text frame with the final bit clear
	quirkErrorCode = -32000     // the code of the error reply
	opPing         = 0x9
)

func newPage(verdict string) *fakePage {
	return &fakePage{boxes: 4, verdict: verdict, tabURL: "https://echovrce.com/device"}
}

func TestAuthorizeTypesTheCodeAndReadsTheFailure(t *testing.T) {
	t.Parallel()
	p := newPage("Code expired or not found. Please generate a new code in the app.")
	srv := p.serve(t)
	res, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{})
	if err != nil {
		t.Fatal(err)
	}
	if got := strings.Join(p.typed, ""); got != "ABCD" {
		t.Errorf("typed %q, want ABCD", got)
	}
	if !p.clicked {
		t.Error("the button was not clicked")
	}
	if res.Outcome != OutcomeFailed || res.Target != "https://echovrce.com/device" {
		t.Errorf("result = %+v", res)
	}
	if len(res.Disabled) != 1 || res.Disabled[0] {
		t.Errorf("the button was disabled at the click: %v", res.Disabled)
	}
}

func TestAuthorizeWithAnUnrecordedPageTextIsUnknownNotSuccess(t *testing.T) {
	t.Parallel()
	p := newPage("Device authorized successfully") // a plausible success text, but none is recorded from a real run
	srv := p.serve(t)
	res, err := Authorize(context.Background(), srv.Listener.Addr().String(), "wxyz", Options{})
	if err != nil || res.Outcome != OutcomeUnknown {
		t.Fatalf("res=%+v err=%v", res, err)
	}
}

func TestAuthorizeCallsOnlyTheNamedMethods(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err != nil {
		t.Fatal(err)
	}
	for _, m := range p.methods {
		if m != "Runtime.evaluate" && m != "Input.insertText" {
			t.Errorf("an unexpected devtools method was called: %s (no cookie, storage or network read is allowed)", m)
		}
	}
}

func TestAuthorizeRefusals(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	srv := p.serve(t)
	addr := srv.Listener.Addr().String()
	for _, code := range []string{"ABC", "ABCDE", "AB D", ""} {
		if _, err := Authorize(context.Background(), addr, code, Options{}); err == nil {
			t.Errorf("code %q was accepted", code)
		}
	}
	if len(p.methods) != 0 {
		t.Errorf("a bad code reached the page: %v", p.methods)
	}
	p.boxes = 3
	if _, err := Authorize(context.Background(), addr, "ABCD", Options{}); err == nil || len(p.typed) != 0 {
		t.Errorf("a page with 3 boxes was typed into: err=%v typed=%v", err, p.typed)
	}
}

func TestAuthorizeRefusesAButtonThatStaysDisabled(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	p.stuck = true
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || p.clicked {
		t.Errorf("a disabled button was clicked or accepted: err=%v clicked=%v", err, p.clicked)
	}
}

func TestAuthorizeStopsOnEveryMisbehavingReply(t *testing.T) {
	t.Parallel()
	// Each quirk and the words of the error it must end in: the reason is named, not just a failure.
	for quirk, reason := range map[string]string{
		quirkError:    "devtools Runtime.evaluate",
		quirkThrow:    "page script threw",
		quirkClose:    "EOF",
		quirkPing:     "unsupported websocket frame",
		quirkMasked:   "is masked",
		quirkFragment: "final false",
	} {
		p := newPage("x")
		p.quirk = quirk
		srv := p.serve(t)
		if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || !strings.Contains(err.Error(), reason) {
			t.Errorf("%s: Authorize error = %v, want one that contains %q", quirk, err, reason)
		}
		if len(p.typed) != 0 || p.clicked {
			t.Errorf("%s: the page was typed into or clicked: %v %v", quirk, p.typed, p.clicked)
		}
	}
}

func TestAuthorizeStopsAtOnceWhenTheContextEndsDuringAPause(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.onType = cancel // the context ends right after the first character, while Authorize pauses
	srv := p.serve(t)
	_, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{KeyDelay: time.Hour})
	if !errors.Is(err, context.Canceled) {
		t.Errorf("Authorize error = %v, want context.Canceled", err)
	}
	if p.clicked || len(p.typed) != 1 {
		t.Errorf("typed %v, clicked %v: the pause did not end the call after the first character", p.typed, p.clicked)
	}
}

func TestAuthorizeStopsAtOnceWhenTheContextEndsWhileWaitingForTheAnswer(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.onClick = cancel // the context ends right after the click, while Authorize waits for the page to answer
	srv := p.serve(t)
	res, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{SettleDelay: time.Hour})
	if !errors.Is(err, context.Canceled) || len(res.Lines) != 0 {
		t.Errorf("Authorize = %+v, %v: want context.Canceled and no page lines read", res, err)
	}
}

func TestDefaultOptionsAreTheProductionDelays(t *testing.T) {
	t.Parallel()
	if o := DefaultOptions(); o.KeyDelay != KeyDelay || o.SettleDelay != SettleDelay || o.LoadDelay != LoadDelay {
		t.Errorf("DefaultOptions = %+v", o)
	}
}

func TestDialWSRefusesAURLThatIsNotWS(t *testing.T) {
	t.Parallel()
	// The fake page really speaks websocket on this address, so only the scheme check can refuse the other schemes.
	srv := newPage("x").serve(t)
	addr := srv.Listener.Addr().String()
	for _, u := range []string{"wss://" + addr + "/devtools/page/x", "http://" + addr + "/devtools/page/x", "://bad"} {
		if _, err := dialWS(u); err == nil {
			t.Errorf("dialWS(%q) succeeded", u)
		}
	}
	w, err := dialWS("ws://" + addr + "/devtools/page/x")
	if err != nil {
		t.Fatalf("a ws:// url to a websocket server was refused: %v", err)
	}
	w.close()
}

func TestAuthorizeRefusesAWrongWebsocketAccept(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	p.badAccept = true
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil {
		t.Error("an upgrade with a wrong Sec-WebSocket-Accept was accepted")
	}
	if len(p.methods) != 0 {
		t.Errorf("a refused upgrade reached the page: %v", p.methods)
	}
}

func TestIsDevicePage(t *testing.T) {
	t.Parallel()
	for _, u := range []string{"https://echovrce.com/device", "https://echovrce.com/device/"} {
		if !isDevicePage(u) {
			t.Errorf("%q was refused", u)
		}
	}
	for _, u := range []string{
		"https://echovrce.com/",
		"https://echovrce.com.evil.example/device",
		"https://evilechovrce.com/device",
		"http://echovrce.com/device",
		"https://evil.example/?https://echovrce.com/device",
		"about:blank",
		"://bad",
	} {
		if isDevicePage(u) {
			t.Errorf("%q was accepted as the device page", u)
		}
	}
}

func TestAuthorizeOpensItsOwnTabAndClosesIt(t *testing.T) {
	t.Parallel()
	p := newPage("Code expired or not found.")
	srv := p.serve(t)
	res, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{})
	if err != nil {
		t.Fatal(err)
	}
	want := []string{"PUT /json/new?https://echovrce.com/device", "WS /page", "GET /json/close/" + newTabID}
	if strings.Join(p.paths, "|") != strings.Join(want, "|") {
		t.Errorf("requests = %v, want exactly %v (no tab list, one tab opened, that tab closed)", p.paths, want)
	}
	if !p.closed || !res.Closed || res.TargetID != newTabID {
		t.Errorf("closed=%v res.Closed=%v res.TargetID=%q, want true, true, %q", p.closed, res.Closed, res.TargetID, newTabID)
	}
}

func TestAuthorizeClosesItsTabOnEveryEnd(t *testing.T) {
	t.Parallel()
	for name, setup := range map[string]func(p *fakePage){
		"a button that stays disabled": func(p *fakePage) { p.stuck = true },
		"a page with three boxes":      func(p *fakePage) { p.boxes = 3 },
		"a misbehaving reply":          func(p *fakePage) { p.quirk = quirkError },
		"a tab that is not a page":     func(p *fakePage) { p.tabType = "service_worker" },
		"a tab at another address":     func(p *fakePage) { p.tabURL = "https://evil.example/" },
		"a tab with no debugger url":   func(p *fakePage) { p.noWS = true },
	} {
		p := newPage("x")
		setup(p)
		srv := p.serve(t)
		if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil {
			t.Errorf("%s: Authorize succeeded", name)
		}
		if !p.closed {
			t.Errorf("%s: the tab it opened was left open: %v", name, p.paths)
		}
	}
}

func TestAuthorizeClosesItsTabWhenTheContextEnds(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.onClick = cancel
	srv := p.serve(t)
	if _, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{SettleDelay: time.Hour}); !errors.Is(err, context.Canceled) {
		t.Fatalf("Authorize error = %v, want context.Canceled", err)
	}
	if !p.closed {
		t.Errorf("a cancelled call left its tab open: %v", p.paths)
	}
}

func TestAuthorizeWaitsForThePageToLoad(t *testing.T) {
	t.Parallel()
	p := newPage("Code expired or not found.")
	p.loadAfter = 3 // the new tab shows no boxes for its first three counts
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err != nil {
		t.Fatalf("a page that loads after three polls was refused: %v", err)
	}
	if got := strings.Join(p.typed, ""); got != "ABCD" {
		t.Errorf("typed %q, want ABCD", got)
	}
	p = newPage("x")
	p.loadAfter = LoadAttempts // never loads within the polls
	srv = p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || len(p.typed) != 0 {
		t.Errorf("a page that never loaded was typed into: err=%v typed=%v", err, p.typed)
	}
}

func TestAuthorizeRefusesABrowserThatWillNotOpenATab(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	p.newStatus = http.StatusForbidden
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || !strings.Contains(err.Error(), "403") {
		t.Errorf("Authorize error = %v, want one naming status 403", err)
	}
	if len(p.methods) != 0 {
		t.Errorf("a refused tab reached the page: %v", p.methods)
	}
}

func TestClassify(t *testing.T) {
	t.Parallel()
	for _, c := range []struct {
		lines []string
		want  string
	}{
		{[]string{"VERIFICATION FAILED", "Code expired or not found. Please generate a new code in the app."}, OutcomeFailed},
		{[]string{"Authorize Device", "Enter the code shown on your device"}, OutcomeUnknown},
		{[]string{"Device authorized"}, OutcomeUnknown}, // no success text is recorded: a guess is not a success
		{[]string{"Unauthorized"}, OutcomeUnknown},      // a negated form is never a success
		{[]string{"You are not authorized"}, OutcomeUnknown},
		{[]string{"Device authorized", "Verification failed"}, OutcomeFailed},
		{nil, OutcomeUnknown},
	} {
		if got := Classify(c.lines); got != c.want {
			t.Errorf("Classify(%v) = %s, want %s", c.lines, got, c.want)
		}
	}
}

func TestAuthorizeRefusesAnUnsafeTabIDAndSendsNoCloseRequestWithIt(t *testing.T) {
	t.Parallel()
	for _, id := range []string{"../../json/list", "a b", "x?y=1"} {
		p := newPage("x")
		p.badID = id
		srv := p.serve(t)
		if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil {
			t.Errorf("id %q was accepted", id)
		}
		for _, path := range p.paths {
			if strings.Contains(path, "/json/close/") {
				t.Errorf("id %q was put into a close request: %v", id, p.paths)
			}
		}
	}
}

func TestAuthorizeReportsATabThatTheBrowserWouldNotClose(t *testing.T) {
	t.Parallel()
	p := newPage("Code expired or not found.")
	p.closeCode = http.StatusInternalServerError
	srv := p.serve(t)
	res, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{})
	if err != nil {
		t.Fatal(err)
	}
	if res.Closed || res.TargetID != newTabID {
		t.Errorf("Closed=%v TargetID=%q: a refused close must read as not closed, with the id kept", res.Closed, res.TargetID)
	}
}

func TestAuthorizeStopsAtOnceWhenTheContextEndsWhileThePageLoads(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.loadAfter = LoadAttempts
	p.onLoad = cancel // the context ends during the first wait for the boxes
	srv := p.serve(t)
	_, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{LoadDelay: time.Hour})
	if !errors.Is(err, context.Canceled) || len(p.typed) != 0 {
		t.Errorf("Authorize error = %v, typed %v: want context.Canceled and nothing typed", err, p.typed)
	}
	if !p.closed {
		t.Errorf("the tab was left open: %v", p.paths)
	}
}

func TestAuthorizeRefusesATabWithNoDebuggerURLAsNotTheDevicePage(t *testing.T) {
	t.Parallel()
	p := newPage("x")
	p.noWS = true
	srv := p.serve(t)
	if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || !strings.Contains(err.Error(), "not the device page") {
		t.Errorf("Authorize error = %v, want one that says the tab is not the device page", err)
	}
	if !p.closed {
		t.Errorf("the tab was left open: %v", p.paths)
	}
}

func TestAuthorizeClosesTheTabWhenTheContextEndsDuringTheNewTabRequest(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.onNew = cancel // the context ends while the browser is opening the tab
	srv := p.serve(t)
	_, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{})
	if !errors.Is(err, context.Canceled) {
		t.Errorf("Authorize error = %v, want context.Canceled", err)
	}
	if !p.closed {
		t.Errorf("a tab the browser opened was left open after the cancel: %v", p.paths)
	}
	if len(p.methods) != 0 {
		t.Errorf("a cancelled call went on to the page: %v", p.methods)
	}
}

func TestAuthorizeRefusesADebuggerAddressOfAnotherTab(t *testing.T) {
	t.Parallel()
	for _, path := range []string{"/devtools/page/OTHER", "/devtools/browser/TAB-1", "/page"} {
		p := newPage("x")
		p.wsPath = path
		srv := p.serve(t)
		if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil {
			t.Errorf("debugger path %q was accepted", path)
		}
		if !p.closed {
			t.Errorf("debugger path %q: the tab was left open: %v", path, p.paths)
		}
		for _, got := range p.paths {
			if got == "WS /page" {
				t.Errorf("debugger path %q: the tool connected to it", path)
			}
		}
	}
}

func TestAuthorizeDoesNotWaitAfterTheLastCount(t *testing.T) {
	t.Parallel()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	p := newPage("x")
	p.loadAfter = LoadAttempts
	counts := 0
	p.onLoad = func() {
		if counts++; counts == LoadAttempts {
			cancel() // the context ends at the last count: a wait after it would end with the cancel, a refusal comes first
		}
	}
	srv := p.serve(t)
	_, err := Authorize(ctx, srv.Listener.Addr().String(), "ABCD", Options{LoadDelay: time.Millisecond})
	if err == nil || errors.Is(err, context.Canceled) || !strings.Contains(err.Error(), "boxes after") {
		t.Errorf("Authorize error = %v, want the refusal that the page never loaded, not the cancel", err)
	}
	if counts != LoadAttempts {
		t.Errorf("the page's boxes were counted %d times, want %d", counts, LoadAttempts)
	}
}

func TestAuthorizeRefusesADebuggerAddressThatIsNotWS(t *testing.T) {
	t.Parallel()
	for _, scheme := range []string{"wss", "http"} {
		p := newPage("x")
		p.wsScheme = scheme
		srv := p.serve(t)
		// The refusal is the tab check, with its own words: the dial would also fail, but later and with other words.
		if _, err := Authorize(context.Background(), srv.Listener.Addr().String(), "ABCD", Options{}); err == nil || !strings.Contains(err.Error(), "not the device page") {
			t.Errorf("scheme %q: Authorize error = %v, want the tab refusal", scheme, err)
		}
		if !p.closed {
			t.Errorf("scheme %q: the tab was left open: %v", scheme, p.paths)
		}
	}
}
