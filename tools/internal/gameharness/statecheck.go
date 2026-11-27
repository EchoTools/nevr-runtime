package gameharness

import (
	"fmt"
	"sort"
	"strconv"
	"strings"
)

// The checks of a state_until step against the control endpoint's `state` reply: a port of state_matches in
// tools/scenario/run_scenario.py, in the same order, with the same detail text (ADR 0052 decision 1).

// Keys of a state_until spec that name a check.
const (
	specPartyJoinable   = "party_joinable"
	specPath            = "path"
	specPartyMembers    = "party_members"
	specPartyJoining    = "party_joining"
	specFriend          = "friend"
	specFriendInvitable = "friend_invitable"
	specInviteCount     = "invite_count"
)

// invitableYes is the value of a friend row's `invitable` that means the friend can be invited.
const invitableYes = 1

// objectAt returns state[key] as a map, or an empty map when it is absent or not one (Python's state.get(key, {})).
func objectAt(state map[string]any, key string) map[string]any {
	if m, ok := state[key].(map[string]any); ok {
		return m
	}
	return map[string]any{}
}

// listAt returns state[key] as a list, or nil.
func listAt(state map[string]any, key string) []any {
	l, _ := state[key].([]any)
	return l
}

// walkPath follows a dotted path through maps and, where a part is all digits, through lists (recently_met.users.0.name). A part
// that is missing, or that steps into something that is neither, gives nil.
func walkPath(state map[string]any, path string, lists bool) any {
	var value any = state
	for _, part := range strings.Split(path, ".") {
		switch x := value.(type) {
		case map[string]any:
			value = x[part]
		case []any:
			idx, err := strconv.Atoi(part)
			if !lists || err != nil || part == "" || strings.ContainsAny(part, "+-") || idx >= len(x) {
				return nil
			}
			value = x[idx]
		default:
			return nil
		}
	}
	return value
}

// StateValue is a `save` of a state_until step: the value at a dotted path through maps only (a list is not entered).
func StateValue(state map[string]any, path any) any { return walkPath(state, pyStr(path), false) }

// stateMatches reports whether the state satisfies the spec, and a detail line saying what it holds. An error is a spec with no
// check the runner knows, or a number in it that is not one: the step fails with it.
func stateMatches(state map[string]any, spec map[string]any) (bool, string, error) {
	if want, ok := spec[specPartyJoinable]; ok {
		party := objectAt(state, "party")
		return truthy(party["joinable"]) == truthy(want),
			fmt.Sprintf("party id=%s joinable=%s members=%s", pyStr(party["id"]), pyStr(party["joinable"]), pyStr(party["members"])), nil
	}
	if p, ok := spec[specPath]; ok {
		return pathMatches(state, spec, pyStr(p))
	}
	if want, ok := spec[specPartyMembers]; ok {
		party := objectAt(state, "party")
		members, _ := party["members"].([]any)
		n, err := pyInt(want)
		if err != nil {
			return false, "", err
		}
		good := int64(len(members)) == n
		if wantID, ok := spec["party_id"]; good && ok {
			w, err := pyInt(wantID)
			if err != nil {
				return false, "", err
			}
			id, err := intOrZero(party["id"])
			if err != nil {
				return false, "", err
			}
			good = id == w
		}
		return good, fmt.Sprintf("party id=%s members=%s", pyStr(party["id"]), pyRepr(orNilList(members))), nil
	}
	if want, ok := spec[specPartyJoining]; ok {
		party := objectAt(state, "party")
		good := truthy(party["joining"]) == truthy(want)
		if room, ok := spec["party_room"]; good && ok {
			w, err := pyInt(room)
			if err != nil {
				return false, "", err
			}
			have, err := intOrZero(party["room"])
			if err != nil {
				return false, "", err
			}
			good = have == w
		}
		return good, fmt.Sprintf("party id=%s room=%s joining=%s", pyStr(party["id"]), pyStr(party["room"]), pyStr(party["joining"])), nil
	}
	if want, ok := spec[specFriend]; ok {
		return friendMatches(state, want)
	}
	if want, ok := spec[specFriendInvitable]; ok {
		id, err := pyInt(want)
		if err != nil {
			return false, "", err
		}
		row, err := friendRow(state, id)
		if err != nil {
			return false, "", err
		}
		if row == nil {
			return false, fmt.Sprintf("friend %d is not in the roster (%d friends)", id, len(listAt(state, "friends"))), nil
		}
		return pyEqual(row["invitable"], int64(invitableYes)),
			fmt.Sprintf("friend %d online=%s invitable=%s", id, pyStr(row["online"]), pyStr(row["invitable"])), nil
	}
	if want, ok := spec[specInviteCount]; ok {
		invites := listAt(state, "invites")
		n, err := pyInt(want)
		if err != nil {
			return false, "", err
		}
		good := int64(len(invites)) == n
		if sender, ok := spec["invite_sender"]; good && ok {
			w, err := pyInt(sender)
			if err != nil {
				return false, "", err
			}
			good = false
			if len(invites) > 0 {
				first, _ := invites[0].(map[string]any)
				have, err := pyInt(first["sender"])
				if err != nil {
					return false, "", err
				}
				good = have == w
			}
		}
		return good, "invites=" + pyRepr(orNilList(invites)), nil
	}
	keys := make([]string, 0, len(spec))
	for k := range spec {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	return false, "", fmt.Errorf("state_until has no known check: %v", keys)
}

// orNilList returns an empty list for a nil one, so it is written as [].
func orNilList(l []any) any {
	if l == nil {
		return []any{}
	}
	return l
}

// intOrZero is int(v) of a state field that may be absent (Python's int(party.get(key, 0))).
func intOrZero(v any) (int64, error) {
	if v == nil {
		return 0, nil
	}
	return pyInt(v)
}

// friendRow is the roster row whose id is id, or nil.
func friendRow(state map[string]any, id int64) (map[string]any, error) {
	for _, entry := range listAt(state, "friends") {
		row, _ := entry.(map[string]any)
		have, err := pyInt(row["id"])
		if err != nil {
			return nil, err
		}
		if have == id {
			return row, nil
		}
	}
	return nil, nil
}

// friendMatches is the `friend` check: the row with that id has each other listed field equal, compared as text.
func friendMatches(state map[string]any, want any) (bool, string, error) {
	fields, ok := want.(map[string]any)
	if !ok {
		return false, "", fmt.Errorf("friend needs a mapping with an id, not %s", pyRepr(want))
	}
	id, err := pyInt(fields["id"])
	if err != nil {
		return false, "", err
	}
	row, err := friendRow(state, id)
	if err != nil {
		return false, "", err
	}
	if row == nil {
		return false, fmt.Sprintf("friend %d is not in the roster (%d friends)", id, len(listAt(state, "friends"))), nil
	}
	names := make([]string, 0, len(fields))
	for k := range fields {
		if k != "id" {
			names = append(names, k)
		}
	}
	sort.Strings(names)
	good := true
	for _, k := range names {
		if pyStr(row[k]) != pyStr(fields[k]) {
			good = false
		}
	}
	parts := []string{fmt.Sprintf("friend %d", id)}
	for _, k := range []string{"online", "text", "party"} {
		parts = append(parts, k+"="+pyRepr(row[k]))
	}
	return good, strings.Join(parts, " "), nil
}

// pathMatches is the `path` check with its `contains`, `lacks`, `bits_set`, `bits_clear` and `equals` forms.
func pathMatches(state map[string]any, spec map[string]any, path string) (bool, string, error) {
	value := walkPath(state, path, true)
	in, hasIn := spec["contains"]
	out, hasOut := spec["lacks"]
	if hasIn || hasOut {
		if text, ok := value.(string); ok {
			good := (!hasIn || strings.Contains(text, pyStr(in))) && (!hasOut || !strings.Contains(text, pyStr(out)))
			return good, fmt.Sprintf("%s=%s (want text containing %s, lacking %s)", path, pyRepr(value), reprOrNone(in, hasIn), reprOrNone(out, hasOut)), nil
		}
		list, isList := value.([]any)
		good := false
		if isList {
			items := make([]string, len(list))
			for i, e := range list {
				items[i] = pyStr(e)
			}
			good = (!hasIn || contains(items, pyStr(in))) && (!hasOut || !contains(items, pyStr(out)))
		}
		return good, fmt.Sprintf("%s=%s (want contains %s, lacks %s)", path, pyRepr(value), reprOrNone(in, hasIn), reprOrNone(out, hasOut)), nil
	}
	_, hasSet := spec["bits_set"]
	_, hasClear := spec["bits_clear"]
	if hasSet || hasClear {
		maskSet, maskClear := int64(0), int64(0)
		var err error
		if hasSet {
			if maskSet, err = pyInt(spec["bits_set"]); err != nil {
				return false, "", err
			}
		}
		if hasClear {
			if maskClear, err = pyInt(spec["bits_clear"]); err != nil {
				return false, "", err
			}
		}
		var n int64
		isInt := false
		if num, ok := asNumber(value); ok && num.isInt {
			n, isInt = num.i, true
		}
		good := isInt && n&maskSet == maskSet && n&maskClear == 0
		return good, fmt.Sprintf("%s=%s (want bits set %#x, clear %#x)", path, pyRepr(value), maskSet, maskClear), nil
	}
	want := spec["equals"]
	good := value != nil && (pyEqual(value, want) || stringEquals(value, want))
	return good, fmt.Sprintf("%s=%s (want %s)", path, pyRepr(value), pyRepr(want)), nil
}

// stringEquals is `isinstance(want, str) and str(value) == want`.
func stringEquals(value, want any) bool {
	w, ok := want.(string)
	return ok && pyStr(value) == w
}

func reprOrNone(v any, present bool) string {
	if !present {
		return "None"
	}
	return pyRepr(v)
}

func contains(items []string, s string) bool {
	for _, i := range items {
		if i == s {
			return true
		}
	}
	return false
}
