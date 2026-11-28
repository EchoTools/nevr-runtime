package loadcheck

import (
	"bytes"
	"fmt"
)

// nulLiteral finds the one literal NAME <text> in an image's bytes and returns its text: the bytes after "NAME " up to the NUL that
// closes it. The literal opens after a NUL byte, so the same words inside a longer string do not count (ADR 0049, rules D3 and D7).
// An image with no such literal is not an error: found is false, and the caller decides what that means. An image with two, or
// with one that no NUL closes, is an error.
func nulLiteral(image []byte, name string) (text string, found bool, err error) {
	marker := append([]byte{0}, name+" "...)
	first := bytes.Index(image, marker)
	if first < 0 {
		return "", false, nil
	}
	if bytes.Index(image[first+1:], marker) >= 0 {
		return "", false, fmt.Errorf("two %s literals", name)
	}
	body := image[first+1:]
	end := bytes.IndexByte(body, 0)
	if end < 0 {
		return "", false, fmt.Errorf("%s literal is not NUL-bounded", name)
	}
	return string(body[len(name)+1 : end]), true, nil
}
