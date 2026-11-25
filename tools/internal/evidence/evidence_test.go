package evidence

import (
	"strings"
	"testing"
)

const good = `docs: a change (Refs #1)

## Search statement
- ` + "`git grep -n x`" + `: one hit.

## Symbols
Edited: a.

## Commands and results
- ` + "`just build`" + `: exit 0.

## Mutants
None: prose.

## Platform parity
Docs.

Co-Authored-By: A <a@example.org>
`

func TestGreenCompleteMessage(t *testing.T) {
	if m := Missing(good); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

// Planted violation: each section removed in turn is named.
func TestPlantedMissingSectionIsReported(t *testing.T) {
	for _, h := range []string{"## Search statement", "## Symbols", "## Mutants", "## Platform parity", "## Commands and results"} {
		if m := Missing(strings.Replace(good, h, "## Other", 1)); len(m) == 0 {
			t.Errorf("%s removed: nothing missing", h)
		}
	}
}

func TestFixNeedsSiblings(t *testing.T) {
	fix := strings.Replace(good, "docs: a change", "fix(x): a change", 1)
	if m := Missing(fix); len(m) != 1 || !strings.Contains(m[0], "Siblings") {
		t.Fatalf("%v", m)
	}
	if m := Missing(fix + "\n## Siblings\nnone.\n"); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

// emptyMessageMissesAtLeast is the number of items an empty message lacks: the four sections, the commands section, the
// issue reference and the trailer make seven; the test holds it to at least six.
const emptyMessageMissesAtLeast = 6

func TestBadMessagesLackEverything(t *testing.T) {
	if m := Missing(""); len(m) < emptyMessageMissesAtLeast {
		t.Fatalf("%v", m)
	}
}

const issueItem = "an issue reference"

func hasItem(missing []string, want string) bool {
	for _, m := range missing {
		if strings.Contains(m, want) {
			return true
		}
	}
	return false
}

// withSubject swaps the subject line of good and drops its issue reference.
func withSubject(subject string) string {
	_, rest, _ := strings.Cut(good, "\n")
	return subject + "\n" + rest
}

func TestDocsNeedsNoIssue(t *testing.T) {
	for _, subject := range []string{"docs: a change", "docs(scope): a change", "Docs: a change", "DOCS(x)!: a change", "docs!: a change"} {
		if m := Missing(withSubject(subject)); len(m) != 0 {
			t.Errorf("%q: %v", subject, m)
		}
	}
}

func TestDocsWithAnIssueStillPasses(t *testing.T) {
	if m := Missing(good); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

func TestOtherTypesAndUnparseableSubjectsNeedAnIssue(t *testing.T) {
	for _, subject := range []string{"fix: a change", "feat(x): a change", "fix!: a change", "a change", "docs a change", "docs : a change", "documentation: a change", ": a change", ""} {
		msg := withSubject(subject) + "\n## Siblings\nnone.\n"
		if m := Missing(msg); !hasItem(m, issueItem) {
			t.Errorf("%q: issue reference not demanded: %v", subject, m)
		}
	}
}

func TestDocsMissingASectionIsStillRefused(t *testing.T) {
	msg := strings.Replace(withSubject("docs: a change"), "## Mutants", "## Other", 1)
	m := Missing(msg)
	if !hasItem(m, "## Mutants") || hasItem(m, issueItem) {
		t.Fatalf("%v", m)
	}
}

const noIssueReason = "one-shot cleanup with no issue behind it"

// noIssueMessage is a message of the given subject type with no issue reference and the given text appended to its body.
func noIssueMessage(subject, extra string) string {
	return withSubject(subject) + "\n## Siblings\nnone.\n\n" + extra + "\n"
}

func TestNoIssueTrailerReplacesTheReference(t *testing.T) {
	for _, subject := range []string{"fix: a change", "feat(x): a change"} {
		for _, key := range []string{"No-Issue", "no-issue", "NO-ISSUE"} {
			if m := Missing(noIssueMessage(subject, key+": "+noIssueReason)); len(m) != 0 {
				t.Errorf("%q %q: %v", subject, key, m)
			}
		}
	}
}

func TestNoIssueTrailerNeedsAReasonOnItsLine(t *testing.T) {
	for _, extra := range []string{"No-Issue:", "No-Issue:   ", "No-Issue:\t", "No-Issue:\nsomething on the next line"} {
		if m := Missing(noIssueMessage("feat: a change", extra)); !hasItem(m, issueItem) {
			t.Errorf("%q: issue item not demanded: %v", extra, m)
		}
	}
}

func TestNoIssueMustStartTheLine(t *testing.T) {
	for _, extra := range []string{" No-Issue: " + noIssueReason, "\tNo-Issue: " + noIssueReason, "the text reads No-Issue: " + noIssueReason} {
		if m := Missing(noIssueMessage("feat: a change", extra)); !hasItem(m, issueItem) {
			t.Errorf("%q: issue item not demanded: %v", extra, m)
		}
	}
}

func TestIssueItemNamesTheWayOut(t *testing.T) {
	m := Missing(noIssueMessage("feat: a change", ""))
	if !hasItem(m, "No-Issue: <reason>") {
		t.Fatalf("%v", m)
	}
}

func TestReferenceAndNoIssueTogetherPass(t *testing.T) {
	msg := noIssueMessage("feat: a change (Refs #1)", "No-Issue: "+noIssueReason)
	if m := Missing(msg); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

func TestNoIssueDoesNotExcuseAMissingSection(t *testing.T) {
	msg := strings.Replace(noIssueMessage("feat: a change", "No-Issue: "+noIssueReason), "## Mutants", "## Other", 1)
	m := Missing(msg)
	if !hasItem(m, "## Mutants") || hasItem(m, issueItem) {
		t.Fatalf("%v", m)
	}
	fix := withSubject("fix: a change") + "\nNo-Issue: " + noIssueReason + "\n"
	if m := Missing(fix); len(m) != 1 || !strings.Contains(m[0], "Siblings") {
		t.Fatalf("%v", m)
	}
}

// The trailer rule (AGENTS.md "Commit identity", "Credit the people whose work we integrate"): a person's credit is a
// GitHub noreply trailer; exactly one other Co-Authored-By names the agent; a trailer that names a model is refused.

const (
	agentLine = "Co-Authored-By: nevr-runtime-engineer <agents@sprock.io>"
	personA   = "Co-Authored-By: Jane Doe <12345+jane-doe@users.noreply.github.com>"
	personB   = "Co-Authored-By: Bob X <67890+bob-x@users.noreply.github.com>"
)

// withTrailers returns good with its one Co-Authored-By line replaced by the given trailer lines.
func withTrailers(lines ...string) string {
	return strings.Replace(good, "Co-Authored-By: A <a@example.org>\n", strings.Join(lines, "\n")+"\n", 1)
}

// A model's line must be refused AS A MODEL (the item says "names a model"), not merely counted as a second agent: a
// model mutated into an agent would otherwise still be refused, with a different item.
func TestAModelTrailerBesideTheAgentIsRefused(t *testing.T) {
	for _, name := range []string{
		"Claude <helper@example.org>", "Claude Opus 5.5 <helper@example.org>", "Opus 5.5 <helper@example.org>",
		"Sonnet 5.5 <helper@example.org>", "Haiku <helper@example.org>", "Fable 2 <helper@example.org>",
		"claude haiku 5.5 <helper@example.org>",
	} {
		line := "Co-Authored-By: " + name
		m := Missing(withTrailers(agentLine, line))
		if !hasItem(m, line) || !hasItem(m, "names a model") || len(m) != 1 {
			t.Errorf("%q: want exactly the model line refused as a model: %v", line, m)
		}
	}
}

func TestAModelNamedWithAPersonCreditIsRefused(t *testing.T) {
	line := "Co-Authored-By: Claude <12345+claude@users.noreply.github.com>"
	if m := Missing(withTrailers(agentLine, line)); !hasItem(m, line) || !hasItem(m, "names a model") || len(m) != 1 {
		t.Errorf("a model under a noreply address passed: %v", m)
	}
}

func TestTheAnthropicNoReplyAddressIsRefused(t *testing.T) {
	for _, line := range []string{
		"Co-Authored-By: Sprock Helper <noreply@anthropic.com>",
		"Co-Authored-By: Sprock Helper <NoReply@Anthropic.com>",
	} {
		if m := Missing(withTrailers(agentLine, line)); !hasItem(m, line) || !hasItem(m, "names a model") || len(m) != 1 {
			t.Errorf("%q: not refused as a model: %v", line, m)
		}
	}
}

func TestAWordThatOnlyStartsWithAModelNameIsNotAModel(t *testing.T) {
	line := "Co-Authored-By: Claudette <helper@example.org>"
	if m := Missing(withTrailers(agentLine, line)); hasItem(m, "names a model") {
		t.Errorf("%q refused as a model: %v", line, m)
	}
}

func TestTwoAgentTrailersAreRefusedNamingBoth(t *testing.T) {
	other := "Co-Authored-By: nevr-work <work@sprock.io>"
	m := Missing(withTrailers(agentLine, other))
	if !hasItem(m, agentLine) || !hasItem(m, other) || len(m) != 1 {
		t.Fatalf("%v", m)
	}
}

func TestOneAgentWithPersonCreditsIsAccepted(t *testing.T) {
	if m := Missing(withTrailers(agentLine, personA, personB)); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

func TestOneAgentAloneIsAccepted(t *testing.T) {
	if m := Missing(withTrailers(agentLine)); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

func TestOnlyPersonCreditsIsRefusedAsNoAgent(t *testing.T) {
	m := Missing(withTrailers(personA, personB))
	if len(m) != 1 || !hasItem(m, "a Co-Authored-By trailer") {
		t.Fatalf("%v", m)
	}
}

// An address that is not exactly the noreply form of a person is an agent trailer, so beside another agent it is refused.
func TestANonPersonAddressCountsAsAnAgent(t *testing.T) {
	for _, line := range []string{
		"Co-Authored-By: Jane <jane@users.noreply.github.com>",
		"Co-Authored-By: Jane <+jane@users.noreply.github.com>",
		"Co-Authored-By: Jane <12-jane@users.noreply.github.com>",
		"Co-Authored-By: Jane <12+jane@users-noreply-github-com>",
		"Co-Authored-By: Jane <12+jane@users.noreply.github.com.example.org>",
		"Co-Authored-By: Jane <12+jane.x@users.noreply.github.com>",
		"Co-Authored-By: Jane <x12+jane@users.noreply.github.com>",
		"Co-Authored-By: Jane <12+jane@users-noreply.github.com>",
	} {
		if m := Missing(withTrailers(agentLine, line)); !hasItem(m, line) || len(m) != 1 {
			t.Errorf("%q: not counted as an agent: %v", line, m)
		}
	}
}

// git reads a trailer key in any case, so the key is matched in any case: a model's trailer in lower case is refused, a
// lone agent trailer in lower case is the one agent, and a second agent in lower case is refused with the first.
func TestTheTrailerKeyIsReadInAnyCase(t *testing.T) {
	for _, key := range []string{"Co-authored-by", "co-authored-by", "CO-AUTHORED-BY"} {
		model := key + ": Claude Opus 5.5 <noreply@anthropic.com>"
		if m := Missing(withTrailers(agentLine, model)); !hasItem(m, model) || !hasItem(m, "names a model") || len(m) != 1 {
			t.Errorf("%q: model trailer not refused as a model: %v", model, m)
		}
		agent := key + ": nevr-work <work@sprock.io>"
		if m := Missing(withTrailers(agent)); len(m) != 0 {
			t.Errorf("%q: lone agent trailer not accepted: %v", agent, m)
		}
		if m := Missing(withTrailers(agentLine, agent)); !hasItem(m, agent) || !hasItem(m, agentLine) || len(m) != 1 {
			t.Errorf("%q: second agent trailer not refused with the first: %v", agent, m)
		}
	}
}

// The author is the user, and a trailer that names the author is not a co-author (AGENTS.md "Commit identity"): such a
// trailer is refused whatever its form, and a person's noreply credit is still accepted.
const authorEmail = "a@sprock.io"

func TestTheAuthorsOwnAddressIsRefused(t *testing.T) {
	authorLine := "Co-Authored-By: Andrew Bates <a@sprock.io>"
	m := MissingAuthored(withTrailers(agentLine, authorLine), authorEmail)
	if !hasItem(m, authorLine) || !hasItem(m, "the author is not a co-author") || len(m) != 1 {
		t.Fatalf("%v", m)
	}
}

func TestTheAuthorsAddressIsRefusedInAnyCaseAndNoreplyForm(t *testing.T) {
	upper := "Co-Authored-By: Andrew Bates <A@Sprock.io>"
	if m := MissingAuthored(withTrailers(agentLine, upper), authorEmail); !hasItem(m, upper) || !hasItem(m, "the author is not a co-author") || len(m) != 1 {
		t.Errorf("%q: %v", upper, m)
	}
	noreply := "Co-Authored-By: Andrew Bates <12345+andrew@users.noreply.github.com>"
	if m := MissingAuthored(withTrailers(agentLine, noreply), "12345+andrew@users.noreply.github.com"); !hasItem(m, noreply) || !hasItem(m, "the author is not a co-author") || len(m) != 1 {
		t.Errorf("%q: %v", noreply, m)
	}
}

func TestAPersonsNoreplyCreditIsStillAcceptedWithTheAuthorKnown(t *testing.T) {
	if m := MissingAuthored(withTrailers(agentLine, personA, personB), authorEmail); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

// With no author known (the -file mode), the author rule is not checked.
// With no author known, a trailer with that address is only an agent, so it is the one agent and is accepted.
func TestWithNoAuthorKnownTheRuleIsNotChecked(t *testing.T) {
	if m := MissingAuthored(withTrailers("Co-Authored-By: Andrew Bates <a@sprock.io>"), ""); len(m) != 0 {
		t.Fatalf("%v", m)
	}
	// An agent trailer with no address matches no author: with no author known it is still the one agent.
	if m := MissingAuthored(withTrailers("Co-Authored-By: nevr-work"), ""); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}

func TestALoneAuthorTrailerIsNoAgent(t *testing.T) {
	authorLine := "Co-Authored-By: Andrew Bates <a@sprock.io>"
	m := MissingAuthored(withTrailers(authorLine), authorEmail)
	if !hasItem(m, authorLine) || !hasItem(m, "a Co-Authored-By trailer") || len(m) != 2 {
		t.Fatalf("%v", m)
	}
}

// The -rev mode reads the author with the message: SplitAuthor takes "%ae" on the first line, the message after it.
func TestSplitAuthorReadsTheFirstLine(t *testing.T) {
	email, msg := SplitAuthor("a@sprock.io\nfix(x): a change\n\nbody\n")
	if email != "a@sprock.io" || msg != "fix(x): a change\n\nbody\n" {
		t.Fatalf("email %q, message %q", email, msg)
	}
}

func TestOtherTrailersAreNotTouched(t *testing.T) {
	msg := withTrailers(agentLine) + "Cat-Defect: none\nReviewed-by-report: x\n"
	if m := Missing(msg); len(m) != 0 {
		t.Fatalf("%v", m)
	}
}
