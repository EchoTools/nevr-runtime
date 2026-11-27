// Package devauth authorises a headset's 4-character device code through a signed-in browser (#1202).
//
// It opens a tab of its own at the page https://echovrce.com/device, drives that tab over the Chrome DevTools Protocol
// (https://chromedevtools.github.io/devtools-protocol/): Runtime.evaluate to find the four one-character boxes and the
// "Authorize Device" button, Input.insertText to type each character into the focused box. The page sends its own verify
// request with its own session: this package never reads, holds, prints or stores a token, and never calls the endpoint.
// The module has no websocket dependency and the standard library has none, so ws.go is a small client of its own (about 150 lines).
package devauth

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"time"
)

const (
	// DefaultCDP is the address of the browser's remote-debugging endpoint (the usual first port of a Chromium-family browser).
	DefaultCDP = "127.0.0.1:9222"
	// PageHost and PagePath name the only tab that is touched.
	PageHost = "echovrce.com"
	PagePath = "/device"
	PageURL  = "https://" + PageHost + PagePath
	// CodeLen is the length of a device code; BoxSelector finds its boxes.
	CodeLen     = 4
	BoxSelector = "input[type=text]"
	// ButtonPrefix starts the text of the page's button.
	ButtonPrefix = "Authorize Device"
	// SettleDelay is the default wait after the click for the page to show its answer.
	SettleDelay = 2500 * time.Millisecond
	// KeyDelay is the default pause after each typed character.
	KeyDelay = 80 * time.Millisecond
	// CallTimeout bounds one whole call.
	CallTimeout = 20 * time.Second
	// MaxResultLines caps the page lines returned.
	MaxResultLines = 12
	// LoadDelay is the default wait between two counts of the page's boxes while the new tab loads; LoadAttempts is how many counts
	// are made before the page is refused.
	LoadDelay    = 500 * time.Millisecond
	LoadAttempts = 20
	// OpenTimeout bounds the request that opens the tab; CloseTimeout bounds the request that closes it. Both run on a context that
	// ignores the call's cancel, so a tab the browser has opened is never left without a close.
	OpenTimeout  = 5 * time.Second
	CloseTimeout = 5 * time.Second
	// debuggerPathPrefix starts the debugger path of a page tab; the tab id follows it.
	debuggerPathPrefix = "/devtools/page/"
	// newTabPath and closeTabPath are the browser's devtools http endpoints that open and close one tab; a Chromium-family browser
	// accepts PUT for the first and GET for the second. No endpoint that lists the browser's tabs is ever called.
	newTabPath   = "/json/new"
	closeTabPath = "/json/close/"
)

// codeRe is the shape of a device code: four letters or digits.
var codeRe = regexp.MustCompile(`^[A-Za-z0-9]{4}$`)

// tabIDRe is the shape of a devtools target id: the id is put into a request path, so nothing else is allowed.
var tabIDRe = regexp.MustCompile(`^[A-Za-z0-9-]{1,64}$`)

// Result is what one call saw. TargetID is the id of the tab this call opened, and Closed says whether it closed that tab.
type Result struct {
	Target   string        `json:"target"`
	TargetID string        `json:"target_id"`
	Closed   bool          `json:"tab_closed"`
	Lines    []string      `json:"lines"`
	Outcome  string        `json:"outcome"`
	Latency  time.Duration `json:"-"`
	Disabled []bool        `json:"button_disabled_before_click"`
}

// Outcome words: the page's own text decides. Only a failure text is recognised today: the page's success text has not been
// recorded from a real run, so a page that shows no failure text is "unknown", never "success" (KNOWN-WRONG #1202).
const (
	OutcomeFailed  = "failed"
	OutcomeSuccess = "success"
	OutcomeUnknown = "unknown"
)

var failedRe = regexp.MustCompile(`(?i)verification failed|expired or not found|invalid`)

// Classify reads the outcome from the page's lines: a failure text is "failed"; anything else is "unknown" until the success text of a
// real run is recorded here with a test. OutcomeSuccess is therefore not returned yet (a negated form such as "Unauthorized" must
// never be read as a success by a guessed pattern).
func Classify(lines []string) string {
	joined := strings.Join(lines, "\n")
	if failedRe.MatchString(joined) {
		return OutcomeFailed
	}
	return OutcomeUnknown
}

// ValidCode reports whether code has the shape of a device code.
func ValidCode(code string) bool { return codeRe.MatchString(code) }

// newTab is the browser's answer to the request that opens one tab.
type newTab struct {
	ID  string `json:"id"`
	URL string `json:"url"`
	WS  string `json:"webSocketDebuggerUrl"`
	Typ string `json:"type"`
}

// isDevicePage reports whether raw is the device page: https, the page host, the page path (a trailing slash allowed).
func isDevicePage(raw string) bool {
	u, err := url.Parse(raw)
	return err == nil && u.Scheme == "https" && u.Host == PageHost && strings.TrimRight(u.Path, "/") == PagePath
}

// devtoolsRequest makes one request of the browser's devtools http endpoint and returns the status and the body.
func devtoolsRequest(ctx context.Context, method, cdpAddr, path string) (int, []byte, error) {
	req, err := http.NewRequestWithContext(ctx, method, "http://"+cdpAddr+path, nil)
	if err != nil {
		return 0, nil, err
	}
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		return 0, nil, fmt.Errorf("devtools endpoint %s: %w (start the browser with --remote-debugging-port)", cdpAddr, err)
	}
	defer resp.Body.Close()
	body, err := io.ReadAll(io.LimitReader(resp.Body, maxFrameBytes))
	return resp.StatusCode, body, err
}

// debuggerIsFor reports whether wsURL is the debugger address of the page tab with this id on a ws:// url: the tool connects
// only to the tab it opened.
func debuggerIsFor(wsURL, id string) bool {
	u, err := url.Parse(wsURL)
	return err == nil && u.Scheme == "ws" && u.Path == debuggerPathPrefix+id
}

// openTab opens one new tab at the device page and returns it. It never lists the browser's tabs, so it reads nothing of the
// others. The request runs on a context that ignores the caller's cancel (with OpenTimeout), so a cancel cannot leave the
// browser with an opened tab the tool never learned the id of. When the browser answered with a tab that is not a page at the
// device address, or whose debugger address is not its own, the tab is still returned (with its id) together with the error, so
// the caller closes it; an answer with no usable id names no tab to close, and none is returned.
func openTab(parent context.Context, cdpAddr string) (newTab, error) {
	ctx, cancel := context.WithTimeout(context.WithoutCancel(parent), OpenTimeout)
	defer cancel()
	status, body, err := devtoolsRequest(ctx, http.MethodPut, cdpAddr, newTabPath+"?"+PageURL)
	if err != nil {
		return newTab{}, err
	}
	if status != http.StatusOK {
		return newTab{}, fmt.Errorf("devtools endpoint %s refused to open a tab: status %d", cdpAddr, status)
	}
	var t newTab
	if err := json.Unmarshal(body, &t); err != nil {
		return newTab{}, fmt.Errorf("devtools endpoint %s: the new tab's answer is not json: %w", cdpAddr, err)
	}
	if !tabIDRe.MatchString(t.ID) {
		return newTab{}, fmt.Errorf("devtools endpoint %s: the new tab has no usable id", cdpAddr)
	}
	if t.Typ != "page" || !isDevicePage(t.URL) || !debuggerIsFor(t.WS, t.ID) {
		return t, fmt.Errorf("the new tab is not the device page (type %q, url %q)", t.Typ, t.URL)
	}
	return t, nil
}

// closeTab closes the tab with this id, on a context of its own so a call that was cancelled still closes its tab.
func closeTab(parent context.Context, cdpAddr, id string) error {
	ctx, cancel := context.WithTimeout(context.WithoutCancel(parent), CloseTimeout)
	defer cancel()
	status, _, err := devtoolsRequest(ctx, http.MethodGet, cdpAddr, closeTabPath+id)
	if err != nil {
		return err
	}
	if status != http.StatusOK {
		return fmt.Errorf("devtools endpoint %s refused to close tab %s: status %d", cdpAddr, id, status)
	}
	return nil
}

type cdp struct {
	w  *wsConn
	id int
}

type reply struct {
	ID     int `json:"id"`
	Result struct {
		Result struct {
			Value json.RawMessage `json:"value"`
		} `json:"result"`
		ExceptionDetails json.RawMessage `json:"exceptionDetails"`
	} `json:"result"`
	Error json.RawMessage `json:"error"`
}

func (c *cdp) call(method string, params map[string]any) (reply, error) {
	c.id++
	b, _ := json.Marshal(map[string]any{"id": c.id, "method": method, "params": params})
	if err := c.w.writeText(b); err != nil {
		return reply{}, err
	}
	for {
		m, err := c.w.readText()
		if err != nil {
			return reply{}, err
		}
		var r reply
		if json.Unmarshal(m, &r) != nil || r.ID != c.id {
			continue // an event, or another call's reply
		}
		if len(r.Error) > 0 {
			return r, fmt.Errorf("devtools %s: %s", method, r.Error)
		}
		if len(r.Result.ExceptionDetails) > 0 {
			return r, fmt.Errorf("devtools %s: page script threw", method)
		}
		return r, nil
	}
}

func (c *cdp) eval(expr string, out any) error {
	r, err := c.call("Runtime.evaluate", map[string]any{"expression": expr, "awaitPromise": true, "returnByValue": true})
	if err != nil {
		return err
	}
	if out == nil || len(r.Result.Result.Value) == 0 {
		return nil
	}
	return json.Unmarshal(r.Result.Result.Value, out)
}

const (
	jsCount     = `document.querySelectorAll('` + BoxSelector + `').length`
	jsButton    = `[...document.querySelectorAll('button')].filter(b=>b.innerText.startsWith('` + ButtonPrefix + `'))`
	jsLinesHead = `document.body.innerText.split('\n').filter(l=>/author|invalid|expired|success|error|fail|code|device/i.test(l)).slice(0,`
)

// Options are the delays of one call: the pause after each typed character, the wait after the click and the wait between two
// counts of the page's boxes while it loads. DefaultOptions is the
// production value; a test passes zero delays.
type Options struct {
	KeyDelay    time.Duration
	SettleDelay time.Duration
	LoadDelay   time.Duration
}

// DefaultOptions is what the command uses.
func DefaultOptions() Options {
	return Options{KeyDelay: KeyDelay, SettleDelay: SettleDelay, LoadDelay: LoadDelay}
}

// pause waits d, or until ctx ends.
func pause(ctx context.Context, d time.Duration) error {
	if d <= 0 {
		return nil
	}
	timer := time.NewTimer(d)
	defer timer.Stop()
	select {
	case <-timer.C:
		return nil
	case <-ctx.Done():
		return ctx.Err()
	}
}

// Authorize opens a tab of its own at the device page of the browser at cdpAddr (host:port), types code into it, presses its
// button, returns what the page shows and closes the tab. It touches no other tab and never lists them.
func Authorize(parent context.Context, cdpAddr, code string, opt Options) (res Result, err error) {
	start := time.Now()
	if !ValidCode(code) {
		return res, fmt.Errorf("code %q is not %d letters or digits", code, CodeLen)
	}
	ctx, cancel := context.WithTimeout(parent, CallTimeout)
	defer cancel()
	tab, err := openTab(ctx, cdpAddr)
	if tab.ID != "" {
		res.Target, res.TargetID = tab.URL, tab.ID
		defer func() { res.Closed = closeTab(parent, cdpAddr, tab.ID) == nil }()
	}
	if err != nil {
		return res, err
	}
	if err := ctx.Err(); err != nil { // the call ended while the tab opened: the deferred close above still runs
		return res, err
	}
	w, err := dialWS(tab.WS)
	if err != nil {
		return res, err
	}
	defer w.close()
	if dl, ok := ctx.Deadline(); ok {
		w.setDeadline(dl)
	}
	c := &cdp{w: w}
	// A new tab shows no boxes until the page has loaded: count them until there are four or the tries are used.
	var n int
	for try := 0; try < LoadAttempts; try++ {
		if err := c.eval(jsCount, &n); err != nil {
			return res, err
		}
		if n == CodeLen || try == LoadAttempts-1 { // no wait after the last count
			break
		}
		if err := pause(ctx, opt.LoadDelay); err != nil {
			return res, err
		}
	}
	if n != CodeLen {
		return res, fmt.Errorf("the page has %d boxes after %d counts, expected %d", n, LoadAttempts, CodeLen)
	}
	for k, ch := range code {
		if err := c.eval(fmt.Sprintf(`document.querySelectorAll('%s')[%d].focus()`, BoxSelector, k), nil); err != nil {
			return res, err
		}
		if _, err := c.call("Input.insertText", map[string]any{"text": string(ch)}); err != nil {
			return res, err
		}
		if err := pause(ctx, opt.KeyDelay); err != nil {
			return res, err
		}
	}
	if err := c.eval(jsButton+`.map(b=>b.disabled)`, &res.Disabled); err != nil {
		return res, err
	}
	if len(res.Disabled) != 1 || res.Disabled[0] {
		return res, errors.New("the Authorize Device button is missing or still disabled after the four characters")
	}
	if err := c.eval(jsButton+`[0].click()`, nil); err != nil {
		return res, err
	}
	if err := pause(ctx, opt.SettleDelay); err != nil {
		return res, err
	}
	if err := c.eval(fmt.Sprintf("%s%d)", jsLinesHead, MaxResultLines), &res.Lines); err != nil {
		return res, err
	}
	res.Outcome = Classify(res.Lines)
	res.Latency = time.Since(start)
	return res, nil
}
