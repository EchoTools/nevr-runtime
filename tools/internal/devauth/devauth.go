// Package devauth authorises a headset's 4-character device code through a signed-in browser (#1202).
//
// It drives the page https://echovrce.com/device over the Chrome DevTools Protocol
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
)

// codeRe is the shape of a device code: four letters or digits.
var codeRe = regexp.MustCompile(`^[A-Za-z0-9]{4}$`)

// Result is what one call saw.
type Result struct {
	Target   string        `json:"target"`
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

type tab struct {
	URL string `json:"url"`
	WS  string `json:"webSocketDebuggerUrl"`
	Typ string `json:"type"`
}

// PickTab returns the debugger url of the one page at https://echovrce.com/device from a /json/list body.
func PickTab(list []byte) (target, wsURL string, err error) {
	var tabs []tab
	if err := json.Unmarshal(list, &tabs); err != nil {
		return "", "", err
	}
	for _, t := range tabs {
		u, err := url.Parse(t.URL)
		if err != nil || t.Typ != "page" {
			continue
		}
		if u.Scheme == "https" && u.Host == PageHost && strings.TrimRight(u.Path, "/") == PagePath && t.WS != "" {
			return t.URL, t.WS, nil
		}
	}
	return "", "", fmt.Errorf("no open tab at https://%s%s (is the browser signed in with the device page open?)", PageHost, PagePath)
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

// Options are the delays of one call: the pause after each typed character and the wait after the click. DefaultOptions is the
// production value; a test passes zero delays.
type Options struct {
	KeyDelay    time.Duration
	SettleDelay time.Duration
}

// DefaultOptions is what the command uses.
func DefaultOptions() Options { return Options{KeyDelay: KeyDelay, SettleDelay: SettleDelay} }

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

// Authorize types code into the device page at cdpAddr (host:port), presses its button and returns what the page shows.
func Authorize(ctx context.Context, cdpAddr, code string, opt Options) (Result, error) {
	start := time.Now()
	var res Result
	if !ValidCode(code) {
		return res, fmt.Errorf("code %q is not %d letters or digits", code, CodeLen)
	}
	ctx, cancel := context.WithTimeout(ctx, CallTimeout)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, "http://"+cdpAddr+"/json/list", nil)
	if err != nil {
		return res, err
	}
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		return res, fmt.Errorf("devtools endpoint %s: %w (start the browser with --remote-debugging-port)", cdpAddr, err)
	}
	body, err := io.ReadAll(io.LimitReader(resp.Body, maxFrameBytes))
	resp.Body.Close()
	if err != nil {
		return res, err
	}
	target, wsURL, err := PickTab(body)
	if err != nil {
		return res, err
	}
	res.Target = target
	w, err := dialWS(wsURL)
	if err != nil {
		return res, err
	}
	defer w.close()
	if dl, ok := ctx.Deadline(); ok {
		w.setDeadline(dl)
	}
	c := &cdp{w: w}
	var n int
	if err := c.eval(jsCount, &n); err != nil {
		return res, err
	}
	if n != CodeLen {
		return res, fmt.Errorf("the page has %d boxes, expected %d", n, CodeLen)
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
