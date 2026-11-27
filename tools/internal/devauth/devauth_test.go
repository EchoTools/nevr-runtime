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
	stuck     bool   // the button stays disabled whatever is typed
	badAccept bool   // the websocket upgrade answers with a wrong Sec-WebSocket-Accept
	onType    func() // called after each typed character
	onClick   func() // called when the button is clicked
	quirk     string // how the first devtools call is answered instead of normally (the quirk constants)
}

func (p *fakePage) eval(expr string) any {
	switch {
	case strings.Contains(expr, ".length"):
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
		if r.URL.Path == "/json/list" {
			typ := p.tabType
			if typ == "" {
				typ = "page"
			}
			json.NewEncoder(w).Encode([]map[string]string{
				{"type": "page", "url": "https://example.com/", "webSocketDebuggerUrl": "ws://" + srv.Listener.Addr().String() + "/other"},
				{"type": typ, "url": p.tabURL, "webSocketDebuggerUrl": "ws://" + srv.Listener.Addr().String() + "/page"},
			})
			return
		}
		if r.URL.Path != "/page" {
			t.Errorf("a tab other than the device page was opened: %s", r.URL.Path)
			http.NotFound(w, r)
			return
		}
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
	if o := DefaultOptions(); o.KeyDelay != KeyDelay || o.SettleDelay != SettleDelay {
		t.Errorf("DefaultOptions = %+v", o)
	}
}

func TestDialWSRefusesAURLThatIsNotWS(t *testing.T) {
	t.Parallel()
	// The fake page really speaks websocket on this address, so only the scheme check can refuse the other schemes.
	srv := newPage("x").serve(t)
	addr := srv.Listener.Addr().String()
	for _, u := range []string{"wss://" + addr + "/page", "http://" + addr + "/page", "://bad"} {
		if _, err := dialWS(u); err == nil {
			t.Errorf("dialWS(%q) succeeded", u)
		}
	}
	w, err := dialWS("ws://" + addr + "/page")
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

func TestPickTab(t *testing.T) {
	t.Parallel()
	list := func(url, typ string) []byte {
		b, _ := json.Marshal([]map[string]string{{"type": typ, "url": url, "webSocketDebuggerUrl": "ws://x/1"}})
		return b
	}
	if _, w, err := PickTab(list("https://echovrce.com/device", "page")); err != nil || w != "ws://x/1" {
		t.Errorf("the device page was not picked: %v", err)
	}
	if _, _, err := PickTab(list("https://echovrce.com/device/", "page")); err != nil {
		t.Errorf("a trailing slash was refused: %v", err)
	}
	for _, c := range [][2]string{
		{"https://echovrce.com/", "page"},
		{"https://echovrce.com.evil.example/device", "page"},
		{"https://evilechovrce.com/device", "page"},
		{"http://echovrce.com/device", "page"},
		{"https://echovrce.com/device", "service_worker"},
		{"https://evil.example/?https://echovrce.com/device", "page"},
	} {
		if _, _, err := PickTab(list(c[0], c[1])); err == nil {
			t.Errorf("tab %v was picked", c)
		}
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
