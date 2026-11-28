package loadcheck

import "testing"

// TestNulLiteralFindsItsText: the literal is found after a NUL byte and its text runs to the next NUL.
func TestNulLiteralFindsItsText(t *testing.T) {
	image := []byte("junk\x00NEVR-RUNTIME-LIBRARY libnevr-runtime.so\x00more")
	text, found, err := nulLiteral(image, "NEVR-RUNTIME-LIBRARY")
	if err != nil || !found || text != "libnevr-runtime.so" {
		t.Fatalf("nulLiteral = (%q, %v, %v), want (libnevr-runtime.so, true, nil)", text, found, err)
	}
}

// TestNulLiteralAbsent: an image with no such literal is not an error; the caller decides what its absence means.
func TestNulLiteralAbsent(t *testing.T) {
	text, found, err := nulLiteral([]byte("no literal here\x00"), "NEVR-RUNTIME-LIBRARY")
	if err != nil || found || text != "" {
		t.Fatalf("nulLiteral = (%q, %v, %v), want (\"\", false, nil)", text, found, err)
	}
}

// TestNulLiteralNeedsTheLeadingNUL: the name must open a NUL-bounded string, so the same words inside a longer one do not count.
func TestNulLiteralNeedsTheLeadingNUL(t *testing.T) {
	image := []byte("xNEVR-RUNTIME-LIBRARY libnevr-runtime.so\x00")
	_, found, err := nulLiteral(image, "NEVR-RUNTIME-LIBRARY")
	if err != nil || found {
		t.Fatalf("nulLiteral found a literal not opened by NUL: found=%v err=%v", found, err)
	}
}

// TestNulLiteralTwoRefused: two literals of one name are one ambiguous input: an error, not a choice.
func TestNulLiteralTwoRefused(t *testing.T) {
	image := []byte("\x00NEVR-RUNTIME-LIBRARY a.so\x00\x00NEVR-RUNTIME-LIBRARY b.so\x00")
	if _, _, err := nulLiteral(image, "NEVR-RUNTIME-LIBRARY"); err == nil {
		t.Fatal("two literals were accepted")
	}
}

// TestNulLiteralAtTheStart: the literal may begin the image, so its opening NUL is the first byte, and it is still found.
func TestNulLiteralAtTheStart(t *testing.T) {
	text, found, err := nulLiteral([]byte("\x00NEVR-RUNTIME-LIBRARY libnevr-runtime.so\x00"), "NEVR-RUNTIME-LIBRARY")
	if err != nil || !found || text != "libnevr-runtime.so" {
		t.Fatalf("nulLiteral = (%q, %v, %v), want (libnevr-runtime.so, true, nil)", text, found, err)
	}
}

// TestNulLiteralNotNULBounded: a literal with no NUL after its text is refused, because its text cannot be told from what follows.
func TestNulLiteralNotNULBounded(t *testing.T) {
	image := []byte("\x00NEVR-RUNTIME-LIBRARY libnevr-runtime.so")
	if _, _, err := nulLiteral(image, "NEVR-RUNTIME-LIBRARY"); err == nil {
		t.Fatal("a literal with no closing NUL was accepted")
	}
}
