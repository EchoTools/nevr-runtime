package devauth

import (
	"bufio"
	"crypto/rand"
	"crypto/sha1"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"time"
)

// A minimal RFC 6455 client, text frames only: the devtools endpoint of a browser is the one peer. The module has no
// websocket dependency, and a client of this size is smaller than the dependency's review.

const (
	wsGUID        = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
	wsKeyBytes    = 16
	opText        = 0x1
	opClose       = 0x8
	finBit        = 0x80
	maskBit       = 0x80
	opMask        = 0x0F
	len7Max       = 125
	len16Marker   = 126
	len64Marker   = 127
	maxFrameBytes = 16 << 20
	maxLen16      = 0xFFFF
	maskLen       = 4
	dialTimeout   = 5 * time.Second
)

type wsConn struct {
	c net.Conn
	r *bufio.Reader
}

// dialWS opens the websocket at wsURL (ws://host:port/path). Only plain ws on the devtools port is supported.
func dialWS(wsURL string) (*wsConn, error) {
	u, err := url.Parse(wsURL)
	if err != nil || u.Scheme != "ws" {
		return nil, fmt.Errorf("devtools websocket url %q is not a ws:// url", wsURL)
	}
	c, err := net.DialTimeout("tcp", u.Host, dialTimeout)
	if err != nil {
		return nil, err
	}
	keyRaw := make([]byte, wsKeyBytes)
	if _, err := rand.Read(keyRaw); err != nil {
		c.Close()
		return nil, err
	}
	key := base64.StdEncoding.EncodeToString(keyRaw)
	req := "GET " + u.RequestURI() + " HTTP/1.1\r\nHost: " + u.Host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n"
	if _, err := io.WriteString(c, req); err != nil {
		c.Close()
		return nil, err
	}
	br := bufio.NewReader(c)
	resp, err := http.ReadResponse(br, nil)
	if err != nil {
		c.Close()
		return nil, err
	}
	h := sha1.Sum([]byte(key + wsGUID))
	if resp.StatusCode != http.StatusSwitchingProtocols || resp.Header.Get("Sec-WebSocket-Accept") != base64.StdEncoding.EncodeToString(h[:]) {
		c.Close()
		return nil, fmt.Errorf("websocket upgrade refused: HTTP %d", resp.StatusCode)
	}
	return &wsConn{c: c, r: br}, nil
}

func (w *wsConn) close() { _ = w.c.Close() }

// writeText sends one masked text frame (a client frame must be masked).
func (w *wsConn) writeText(p []byte) error {
	hdr := []byte{finBit | opText}
	switch n := len(p); {
	case n <= len7Max:
		hdr = append(hdr, maskBit|byte(n))
	case n <= maxLen16:
		hdr = append(hdr, maskBit|len16Marker, byte(n>>8), byte(n))
	default:
		var b [8]byte
		binary.BigEndian.PutUint64(b[:], uint64(n))
		hdr = append(hdr, maskBit|len64Marker)
		hdr = append(hdr, b[:]...)
	}
	mask := make([]byte, maskLen)
	if _, err := rand.Read(mask); err != nil {
		return err
	}
	hdr = append(hdr, mask...)
	body := make([]byte, len(p))
	for i := range p {
		body[i] = p[i] ^ mask[i%maskLen]
	}
	_, err := w.c.Write(append(hdr, body...))
	return err
}

// readText returns the next text message. A devtools server sends each message as one unmasked, unfragmented text frame: a close
// frame ends the read with io.EOF, and any other frame (ping, fragment, binary, a masked one) is refused with its opcode.
func (w *wsConn) readText() ([]byte, error) {
	var h [2]byte
	if _, err := io.ReadFull(w.r, h[:]); err != nil {
		return nil, err
	}
	fin, op, n := h[0]&finBit != 0, h[0]&opMask, uint64(h[1])
	if h[1]&maskBit != 0 {
		return nil, fmt.Errorf("websocket server frame (opcode %d) is masked", op)
	}
	switch n {
	case len16Marker:
		var b [2]byte
		if _, err := io.ReadFull(w.r, b[:]); err != nil {
			return nil, err
		}
		n = uint64(binary.BigEndian.Uint16(b[:]))
	case len64Marker:
		var b [8]byte
		if _, err := io.ReadFull(w.r, b[:]); err != nil {
			return nil, err
		}
		n = binary.BigEndian.Uint64(b[:])
	}
	if n > maxFrameBytes {
		return nil, errors.New("websocket frame too large")
	}
	payload := make([]byte, n)
	if _, err := io.ReadFull(w.r, payload); err != nil {
		return nil, err
	}
	switch {
	case op == opClose:
		return nil, io.EOF
	case op != opText || !fin:
		return nil, fmt.Errorf("unsupported websocket frame (opcode %d, final %v)", op, fin)
	}
	return payload, nil
}

func (w *wsConn) setDeadline(t time.Time) { _ = w.c.SetDeadline(t) }
