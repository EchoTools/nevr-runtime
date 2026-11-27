package gameharness

import (
	"bufio"
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"strconv"
	"time"
)

// replyTimeout is how long a command waits for its reply. A fire's reply waits for the game's next frame, and one frame can last a
// minute or more while the client loads the social lobby (a 98 s level load was measured on 2026-10-18), so a false "no tick" would
// abort a scenario that would have passed (#674); the Python runner's REPLY_TIMEOUT_SECONDS.
const replyTimeout = 130 * time.Second

// loopback is the only host the control endpoint listens on.
const loopback = "127.0.0.1"

// TCPEndpoint is the control endpoint client: one connection to the game's loopback port, one JSON command per line in, one JSON
// reply per line out (tools/scenario/control.py, scenario_control.cpp).
type TCPEndpoint struct {
	conn    net.Conn
	reader  *bufio.Reader
	timeout time.Duration
}

// DialEndpoint connects to the control endpoint on port.
func DialEndpoint(port int) (Endpoint, error) { return dialEndpoint(port, replyTimeout) }

func dialEndpoint(port int, timeout time.Duration) (*TCPEndpoint, error) {
	conn, err := net.DialTimeout("tcp", net.JoinHostPort(loopback, strconv.Itoa(port)), timeout)
	if err != nil {
		return nil, err
	}
	return &TCPEndpoint{conn: conn, reader: bufio.NewReader(conn), timeout: timeout}, nil
}

// Send writes the command and reads the reply. Numbers in the reply keep their integer form (json.Number).
func (t *TCPEndpoint) Send(command map[string]any) (map[string]any, error) {
	line, err := json.Marshal(command)
	if err != nil {
		return nil, fmt.Errorf("the command cannot be written as JSON: %w", err)
	}
	if err := t.conn.SetDeadline(time.Now().Add(t.timeout)); err != nil {
		return nil, err
	}
	if _, err := t.conn.Write(append(line, '\n')); err != nil {
		return nil, err
	}
	text, err := t.reader.ReadBytes('\n')
	if err != nil {
		if err == io.EOF {
			return nil, fmt.Errorf("control endpoint closed the connection")
		}
		return nil, err
	}
	dec := json.NewDecoder(bytes.NewReader(text))
	dec.UseNumber()
	var reply map[string]any
	if err := dec.Decode(&reply); err != nil {
		return nil, fmt.Errorf("the control endpoint's reply is not a JSON object: %w", err)
	}
	return reply, nil
}

// Close ends the connection.
func (t *TCPEndpoint) Close() error { return t.conn.Close() }
