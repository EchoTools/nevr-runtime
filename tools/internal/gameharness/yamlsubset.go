package gameharness

import (
	"fmt"
	"regexp"
	"strconv"
	"strings"
	"unicode/utf8"
)

// A scenario file is YAML, and the tools module has no YAML library. ParseYAML reads the subset the scenario files use and
// refuses everything else with the line it stopped at, so a feature outside the subset is an error, never a different reading:
//   - block mappings and block lists indented with spaces (a list item may start a mapping: `- name: x`);
//   - flow mappings `{a: 1, b: 'x'}` and flow lists `[a, 'b']`, nested, on one line;
//   - plain, 'single-quoted' and "double-quoted" scalars (the double-quoted escapes are \\ \" \n \t \r \/ \0 and \xNN);
//   - the YAML 1.1 types of PyYAML's safe_load that the files hold: null (~, null), booleans (true, false), decimal integers and
//     floats; the words yes, no, on and off are an error unless quoted, because YAML 1.1 reads them as booleans;
//   - # comments, a blank line anywhere.
// Not read, and an error: anchors, aliases, tags, block scalars (| and >), multi-line scalars, documents, merge keys, duplicate
// keys, tabs in the indentation, a list at the indentation of its key, integers with a leading zero or a base prefix.
//
// The values are map[string]any, []any, string, int64, float64, bool and nil. The test reads the 26 scenario files and compares
// each with what PyYAML's safe_load returned for it.

const (
	delChar            = 0x7f
	c1First            = 0x80
	c1Last             = 0x9f
	lineSeparator      = 0x2028
	paragraphSeparator = 0x2029
	byteOrderMark      = 0xfeff
	dashWidth          = len("- ")
	pairWidth          = len("''")
	decimal            = 10
	hexBase            = 16
	bits8              = 8
	bits64             = 64
)

type yamlLine struct {
	n      int // 1-based line number
	indent int
	text   string // the content: no indentation, no comment, not empty
}

var (
	plainKey  = regexp.MustCompile(`^[A-Za-z0-9_][A-Za-z0-9_.-]*$`)
	intText   = regexp.MustCompile(`^[-+]?[0-9]+$`)
	floatText = regexp.MustCompile(`^([-+]?[0-9]+\.[0-9]*|\.[0-9]+)([eE][-+][0-9]+)?$`)
	// What PyYAML's safe_load reads as something other than a string and this reader does not read: refused, never read as text.
	signedBase = regexp.MustCompile(`^[-+]?0[xXbB]`)
	infNan     = regexp.MustCompile(`^([-+]?\.(?i:inf)|\.(?i:nan))$`)
	timestamp  = regexp.MustCompile(`^[0-9]{4}-[0-9]{1,2}-[0-9]{1,2}`)
	yesNo      = regexp.MustCompile(`^(?i:yes|no|on|off)$`)
	// plainStart is what a plain scalar may start with. Anything else (an indicator such as - ? : , ] } = & * ! | > % @) can mean
	// something else to YAML, so it is refused, never read as text.
	plainStart = regexp.MustCompile(`^([A-Za-z0-9_$(./<~]|[-+][0-9.])`)
	// numberLike is text that starts like a number; with an underscore or a colon in it PyYAML may read a number (1_0.5, 12:30:45).
	numberLike = regexp.MustCompile(`^[-+]?[.0-9][0-9_.eE:+-]*$`)
)

// ParseYAML parses src, the text of one scenario file, into a tree of maps, lists and scalars.
func ParseYAML(src string) (any, error) {
	if err := checkText(src); err != nil {
		return nil, err
	}
	lines, err := yamlLines(src)
	if err != nil {
		return nil, err
	}
	if len(lines) == 0 {
		return nil, fmt.Errorf("the document is empty")
	}
	if lines[0].indent != 0 {
		return nil, fmt.Errorf("line %d: the document starts indented", lines[0].n)
	}
	p := &yamlParser{lines: lines}
	v, err := p.block(0)
	if err != nil {
		return nil, err
	}
	if p.i < len(p.lines) {
		l := p.lines[p.i]
		return nil, fmt.Errorf("line %d: unexpected %q (indent %d)", l.n, l.text, l.indent)
	}
	return v, nil
}

// checkText refuses the characters PyYAML treats as line breaks or refuses: invalid UTF-8, a carriage return that is not part of
// CRLF, any tab (the scenario files hold none), a control character, DEL, the C1 controls (U+0085 is a line break to YAML),
// U+2028, U+2029 and the byte order mark. Each is an error that names its line, never a reading.
func checkText(src string) error {
	if !utf8.ValidString(src) {
		return fmt.Errorf("the text is not valid UTF-8")
	}
	line := 1
	for i, r := range src {
		switch {
		case r == '\n':
			line++
		case r == '\r' && i+1 < len(src) && src[i+1] == '\n':
		case r == '\r':
			return fmt.Errorf("line %d: a carriage return that is not part of a CRLF line break", line)
		case r == '\t':
			return fmt.Errorf("line %d: a tab: this reader reads no tabs (YAML allows them only in some places, and PyYAML refuses others)", line)
		case r < ' ' || r == delChar || r >= c1First && r <= c1Last || r == lineSeparator || r == paragraphSeparator || r == byteOrderMark:
			return fmt.Errorf("line %d: the character U+%04X is a control or line-break character YAML treats specially", line, r)
		}
	}
	return nil
}

// yamlLines drops blank lines and comments and measures the indentation.
func yamlLines(src string) ([]yamlLine, error) {
	var out []yamlLine
	for i, raw := range strings.Split(strings.ReplaceAll(src, "\r\n", "\n"), "\n") {
		n := i + 1
		body := strings.TrimRight(raw, " \t")
		if trimSpaces(body) == "" {
			continue
		}
		indent := len(body) - len(strings.TrimLeft(body, " "))
		if strings.HasPrefix(body[indent:], "\t") {
			return nil, fmt.Errorf("line %d: a tab in the indentation", n)
		}
		text, err := stripComment(body[indent:], n)
		if err != nil {
			return nil, err
		}
		if text == "" {
			continue
		}
		if strings.HasPrefix(text, "---") || strings.HasPrefix(text, "...") {
			return nil, fmt.Errorf("line %d: a document marker is not read", n)
		}
		out = append(out, yamlLine{n: n, indent: indent, text: text})
	}
	return out, nil
}

// startsValue reports whether the quote at s[at] begins a value: the first character, or the first after only spaces following
// `:`, `-`, `[`, `{` or `,`. A quote inside a plain scalar (`it's`, `x "y # z"`) is text.
func startsValue(s string, at int) bool {
	j := at - 1
	for j >= 0 && (s[j] == ' ' || s[j] == '\t') {
		j--
	}
	return j < 0 || strings.ContainsRune(":-[{,", rune(s[j]))
}

// stripComment removes a # comment: a # at the start, or after white space, outside quotes.
func stripComment(s string, n int) (string, error) {
	var quote byte
	for i := 0; i < len(s); i++ {
		c := s[i]
		switch {
		case quote == '\'':
			if c == '\'' {
				if i+1 < len(s) && s[i+1] == '\'' {
					i++
				} else {
					quote = 0
				}
			}
		case quote == '"':
			if c == '\\' {
				i++
			} else if c == '"' {
				quote = 0
			}
		case c == '\'' || c == '"':
			// a quote opens a quoted scalar only where a value starts: after a key's colon, a dash, or a flow bracket or comma
			if startsValue(s, i) {
				quote = c
			}
		case c == '#' && (i == 0 || s[i-1] == ' ' || s[i-1] == '\t'):
			return strings.TrimRight(s[:i], " \t"), nil
		}
	}
	if quote != 0 {
		return "", fmt.Errorf("line %d: a quoted scalar does not end on its line", n)
	}
	return s, nil
}

type yamlParser struct {
	lines []yamlLine
	i     int
}

// block parses the mapping or list whose lines are at exactly indent.
func (p *yamlParser) block(indent int) (any, error) {
	if strings.HasPrefix(p.lines[p.i].text, "- ") || p.lines[p.i].text == "-" {
		return p.list(indent)
	}
	return p.mapping(indent)
}

func (p *yamlParser) mapping(indent int) (any, error) {
	out := map[string]any{}
	for p.i < len(p.lines) && p.lines[p.i].indent == indent {
		l := p.lines[p.i]
		if strings.HasPrefix(l.text, "- ") || l.text == "-" {
			return nil, fmt.Errorf("line %d: a list item inside a mapping at the same indentation", l.n)
		}
		key, rest, err := splitKey(l)
		if err != nil {
			return nil, err
		}
		if _, dup := out[key]; dup {
			return nil, fmt.Errorf("line %d: the key %q is given twice", l.n, key)
		}
		p.i++
		if rest != "" {
			v, err := scalarOrFlow(rest, l.n)
			if err != nil {
				return nil, err
			}
			out[key] = v
			continue
		}
		if p.i < len(p.lines) && p.lines[p.i].indent > indent {
			v, err := p.block(p.lines[p.i].indent)
			if err != nil {
				return nil, err
			}
			out[key] = v
			continue
		}
		out[key] = nil
	}
	if p.i < len(p.lines) && p.lines[p.i].indent > indent {
		l := p.lines[p.i]
		return nil, fmt.Errorf("line %d: unexpected indentation %q", l.n, l.text)
	}
	return out, nil
}

func (p *yamlParser) list(indent int) (any, error) {
	out := []any{}
	for p.i < len(p.lines) && p.lines[p.i].indent == indent && (strings.HasPrefix(p.lines[p.i].text, "- ") || p.lines[p.i].text == "-") {
		l := p.lines[p.i]
		rest := strings.TrimLeft(strings.TrimPrefix(l.text, "-"), " ")
		if rest == "" {
			p.i++
			if p.i < len(p.lines) && p.lines[p.i].indent > indent {
				v, err := p.block(p.lines[p.i].indent)
				if err != nil {
					return nil, err
				}
				out = append(out, v)
				continue
			}
			out = append(out, nil)
			continue
		}
		if rest == "-" || strings.HasPrefix(rest, "- ") {
			return nil, fmt.Errorf("line %d: a list inside a list item on the dash's line is not read", l.n)
		}
		offset := len(l.text) - len(rest)
		if k, _, err := splitKey(yamlLine{n: l.n, text: rest}); err == nil && plainKey.MatchString(k) || strings.HasPrefix(rest, "'") && strings.Contains(rest, "': ") {
			// the item is a mapping that starts on the dash's line: its keys are at the column of the first one
			p.lines[p.i] = yamlLine{n: l.n, indent: indent + offset, text: rest}
			v, err := p.mapping(indent + offset)
			if err != nil {
				return nil, err
			}
			out = append(out, v)
			continue
		}
		p.i++
		v, err := scalarOrFlow(rest, l.n)
		if err != nil {
			return nil, err
		}
		out = append(out, v)
	}
	return out, nil
}

// splitKey splits `key: value` and `key:` at the first colon that ends a plain key.
func splitKey(l yamlLine) (key, rest string, err error) {
	for i := 0; i < len(l.text); i++ {
		if l.text[i] == ':' && (i+1 == len(l.text) || l.text[i+1] == ' ') {
			key = l.text[:i]
			if !plainKey.MatchString(key) {
				return "", "", fmt.Errorf("line %d: %q is not a plain key (letters, digits, _ . -)", l.n, key)
			}
			if err := keyIsText(key); err != nil {
				return "", "", fmt.Errorf("line %d: %v", l.n, err)
			}
			return key, trimSpaces(l.text[i+1:]), nil
		}
		if l.text[i] == '\'' || l.text[i] == '"' || l.text[i] == '{' || l.text[i] == '[' {
			break
		}
	}
	return "", "", fmt.Errorf("line %d: %q is not `key: value`", l.n, l.text)
}

// scalarOrFlow reads the value after a key or a dash: a flow collection, a quoted scalar or a plain one.
func scalarOrFlow(s string, n int) (any, error) {
	f := &flowParser{s: s, n: n}
	v, err := f.value(false)
	if err != nil {
		return nil, err
	}
	f.skipSpace()
	if f.pos < len(f.s) {
		return nil, fmt.Errorf("line %d: unexpected %q after the value", n, f.s[f.pos:])
	}
	return v, nil
}

type flowParser struct {
	s   string
	pos int
	n   int
}

func (f *flowParser) skipSpace() {
	for f.pos < len(f.s) && (f.s[f.pos] == ' ' || f.s[f.pos] == '\t') {
		f.pos++
	}
}

func (f *flowParser) fail(format string, a ...any) error {
	return fmt.Errorf("line %d: %s", f.n, fmt.Sprintf(format, a...))
}

// value reads one value; inFlow says a plain scalar ends at , ] } and not only at the end of the line.
func (f *flowParser) value(inFlow bool) (any, error) {
	f.skipSpace()
	if f.pos >= len(f.s) {
		return nil, f.fail("a value is missing")
	}
	switch c := f.s[f.pos]; c {
	case '{':
		return f.flowMap()
	case '[':
		return f.flowList()
	case '\'':
		return f.singleQuoted()
	case '"':
		return f.doubleQuoted()
	case '&', '*', '!', '|', '>', '%', '@', '`':
		return nil, f.fail("%q starts something this reader does not read (an anchor, alias, tag or block scalar)", string(c))
	}
	return f.plain(inFlow)
}

func (f *flowParser) flowList() (any, error) {
	f.pos++
	out := []any{}
	for {
		f.skipSpace()
		if f.pos >= len(f.s) {
			return nil, f.fail("a flow list is not closed")
		}
		if f.s[f.pos] == ']' {
			f.pos++
			return out, nil
		}
		v, err := f.value(true)
		if err != nil {
			return nil, err
		}
		out = append(out, v)
		f.skipSpace()
		if f.pos < len(f.s) && f.s[f.pos] == ',' {
			f.pos++
		} else if f.pos >= len(f.s) {
			return nil, f.fail("a flow list is not closed")
		} else if f.s[f.pos] != ']' {
			return nil, f.fail("expected , or ] in a flow list at %q", f.s[f.pos:])
		}
	}
}

func (f *flowParser) flowMap() (any, error) {
	f.pos++
	out := map[string]any{}
	for {
		f.skipSpace()
		if f.pos >= len(f.s) {
			return nil, f.fail("a flow mapping is not closed")
		}
		if f.s[f.pos] == '}' {
			f.pos++
			return out, nil
		}
		start := f.pos
		for f.pos < len(f.s) && f.s[f.pos] != ',' && f.s[f.pos] != '}' && !(f.s[f.pos] == ':' && (f.pos+1 == len(f.s) || strings.ContainsRune(" ,}", rune(f.s[f.pos+1])))) {
			f.pos++
		}
		key := trimSpaces(f.s[start:f.pos])
		if f.pos >= len(f.s) || f.s[f.pos] != ':' || !plainKey.MatchString(key) {
			return nil, f.fail("a flow mapping entry is not `key: value` at %q", f.s[start:])
		}
		if err := keyIsText(key); err != nil {
			return nil, f.fail("%v", err)
		}
		f.pos++
		if _, dup := out[key]; dup {
			return nil, f.fail("the key %q is given twice", key)
		}
		v, err := f.value(true)
		if err != nil {
			return nil, err
		}
		out[key] = v
		f.skipSpace()
		if f.pos < len(f.s) && f.s[f.pos] == ',' {
			f.pos++
		} else if f.pos >= len(f.s) {
			return nil, f.fail("a flow mapping is not closed")
		} else if f.s[f.pos] != '}' {
			return nil, f.fail("expected , or } in a flow mapping at %q", f.s[f.pos:])
		}
	}
}

func (f *flowParser) singleQuoted() (any, error) {
	f.pos++
	var b strings.Builder
	for f.pos < len(f.s) {
		c := f.s[f.pos]
		if c == '\'' {
			if f.pos+1 < len(f.s) && f.s[f.pos+1] == '\'' {
				b.WriteByte('\'')
				f.pos += pairWidth
				continue
			}
			f.pos++
			return b.String(), nil
		}
		b.WriteByte(c)
		f.pos++
	}
	return nil, f.fail("a single-quoted scalar is not closed")
}

func (f *flowParser) doubleQuoted() (any, error) {
	f.pos++
	var b strings.Builder
	for f.pos < len(f.s) {
		c := f.s[f.pos]
		switch c {
		case '"':
			f.pos++
			return b.String(), nil
		case '\\':
			if f.pos+1 >= len(f.s) {
				return nil, f.fail("a double-quoted scalar ends in a backslash")
			}
			e := f.s[f.pos+1]
			f.pos += pairWidth
			switch e {
			case '\\', '"', '/':
				b.WriteByte(e)
			case 'n':
				b.WriteByte('\n')
			case 't':
				b.WriteByte('\t')
			case 'r':
				b.WriteByte('\r')
			case '0':
				b.WriteByte(0)
			case 'x':
				const hexDigits = 2
				if f.pos+hexDigits > len(f.s) {
					return nil, f.fail("a \\x escape needs two hex digits")
				}
				v, err := strconv.ParseUint(f.s[f.pos:f.pos+hexDigits], hexBase, bits8)
				if err != nil {
					return nil, f.fail("a \\x escape needs two hex digits: %v", err)
				}
				b.WriteRune(rune(v))
				f.pos += hexDigits
			default:
				return nil, f.fail("the escape \\%c is not read", e)
			}
		default:
			b.WriteByte(c)
			f.pos++
		}
	}
	return nil, f.fail("a double-quoted scalar is not closed")
}

// plain reads an unquoted scalar and gives it its YAML 1.1 type.
func (f *flowParser) plain(inFlow bool) (any, error) {
	start := f.pos
	for f.pos < len(f.s) {
		c := f.s[f.pos]
		if inFlow && (c == ',' || c == ']' || c == '}') {
			break
		}
		if inFlow && (c == '?' || c == '[' || c == '{') {
			return nil, f.fail("a plain scalar inside a flow collection holds %q (quote it): PyYAML refuses it", string(c))
		}
		if c == ':' && (f.pos+1 == len(f.s) || f.s[f.pos+1] == ' ' || inFlow && strings.ContainsRune(",]}", rune(f.s[f.pos+1]))) {
			return nil, f.fail("a plain scalar holds `: ` (quote it): %q", f.s[start:min(f.pos+pairWidth, len(f.s))])
		}
		f.pos++
	}
	text := trimSpaces(f.s[start:f.pos])
	if text == "" {
		return nil, f.fail("a value is missing")
	}
	v, err := classifyPlain(text)
	if err != nil {
		return nil, f.fail("%v", err)
	}
	return v, nil
}

// classifyPlain gives a plain scalar its YAML 1.1 type as PyYAML's safe_load does; a spelling that PyYAML reads as something this
// reader does not read is an error.
func classifyPlain(text string) (any, error) {
	if !plainStart.MatchString(text) {
		return nil, fmt.Errorf("a plain scalar may start with a letter, digit, _, $, (, ., / or <, or with a sign before a digit or a point: %q (quote it)", text)
	}
	if text == "<<" {
		return nil, fmt.Errorf("<< is YAML's merge key: quote it")
	}
	switch text {
	case "~", "null", "Null", "NULL":
		return nil, nil
	case "true", "True", "TRUE":
		return true, nil
	case "false", "False", "FALSE":
		return false, nil
	}
	if yesNo.MatchString(text) {
		return nil, fmt.Errorf("%q is a boolean in YAML 1.1: quote it, or write true or false", text)
	}
	if intText.MatchString(text) {
		digits := strings.TrimLeft(text, "+-")
		if len(digits) > 1 && digits[0] == '0' {
			return nil, fmt.Errorf("%q has a leading zero: YAML 1.1 reads it as octal; quote it", text)
		}
		v, err := strconv.ParseInt(text, decimal, bits64)
		if err != nil {
			return nil, fmt.Errorf("the integer %q does not fit 64 bits", text)
		}
		return v, nil
	}
	if floatText.MatchString(text) {
		v, err := strconv.ParseFloat(text, bits64)
		if err != nil {
			return nil, fmt.Errorf("the number %q: %v", text, err)
		}
		return v, nil
	}
	if signedBase.MatchString(text) || infNan.MatchString(text) || timestamp.MatchString(text) ||
		numberLike.MatchString(text) && strings.ContainsAny(text, "_:") {
		return nil, fmt.Errorf("%q is a number or a date in YAML 1.1 that this reader does not read: quote it", text)
	}
	return text, nil
}

// keyIsText refuses a key that YAML 1.1 reads as a number, boolean, null or date: PyYAML would key the mapping by that value, not
// by the text.
func keyIsText(key string) error {
	v, err := classifyPlain(key)
	if err != nil {
		return fmt.Errorf("the key %q: %v", key, err)
	}
	if _, isText := v.(string); !isText {
		return fmt.Errorf("the key %q is read as %T by YAML 1.1, not as text: quote it", key, v)
	}
	return nil
}

// trimSpaces trims the space character only: strings.TrimSpace also trims no-break and other Unicode spaces, which are part of a
// YAML scalar.
func trimSpaces(s string) string { return strings.Trim(s, " ") }
