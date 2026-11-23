"""#1266: a dedicated server with no ServerDB route stops with a cause instead of dialing a default address.

The route choice is a pure function, ChooseServerDbRoute (src/runtime/server/serverdb_uri.h), driven by the GTests
in src/runtime/tests/test_serverdb_uri.cpp. These sensors cover what no test target links: RequestRegistration in
gameserver_serverdb.cpp asks it, logs the decision at Info, and on kNone calls ServerFatal with the cause before
anything dials. No default ServerDB address is compiled into the runtime.
"""

import re
import unittest
from pathlib import Path

from tools.tests.test_runtime_lifecycle_invariants import extract_braced_function, strip_comments


ROOT = Path(__file__).resolve().parents[2]


def request_registration() -> str:
    # The route, the kNone stop and the connection run after the token, in ContinueRegistration (serverdb_token_wait.h):
    # RequestRegistration only starts the mint. TokenWaitIsOffTheGameThread checks that split.
    source = (ROOT / "src/runtime/server/gameserver_serverdb.cpp").read_text()
    return strip_comments(extract_braced_function(source, "void GameServerLib::ContinueRegistration("))


def registration_entry() -> str:
    source = (ROOT / "src/runtime/server/gameserver_serverdb.cpp").read_text()
    return strip_comments(extract_braced_function(source, "VOID GameServerLib::RequestRegistration("))


def poll_pending_token() -> str:
    source = (ROOT / "src/runtime/server/gameserver_serverdb.cpp").read_text()
    return strip_comments(extract_braced_function(source, "void GameServerLib::PollPendingToken("))


class TokenWaitIsOffTheGameThread(unittest.TestCase):
    """The token mint runs on a worker: RequestRegistration starts it and returns, the tick continues it."""

    def test_request_registration_starts_the_mint_and_connects_nothing(self):
        body = registration_entry()
        self.assertIn("pending->wait.Start(", body, "RequestRegistration no longer starts the token mint")
        self.assertIn("AcquireServerDbToken(result.reason)", body, "the mint lambda lost its AcquireServerDbToken call")
        self.assertNotIn("m_wsClient->Connect(", body, "RequestRegistration connects on the game thread")
        self.assertNotIn("ServerFatal(", body, "RequestRegistration stops the server before the mint is in")

    def test_the_tick_decides_before_it_continues_or_drops(self):
        body = poll_pending_token()
        self.assertIn("if (!m_pendingToken) return;", body, "PollPendingToken must return at once when nothing is held")
        decide = body.find("DecideContinue(cancelled, outcome)")
        self.assertNotEqual(decide, -1, "PollPendingToken does not decide with DecideContinue(cancelled, outcome)")
        drop = re.search(r"if \(decision == nevr_serverdb_token_wait::Decision::kCancel\) \{\s*"
                         r"Log\(EchoVR::LogLevel::Info, \"%s\", nevr_serverdb_token_wait::FormatDropped\(serverId\)\.c_str\(\)\);\s*"
                         r"return;\s*\}", body)
        self.assertIsNotNone(drop, "the cancel branch must log FormatDropped at Info and return")
        held_wait = re.search(r"if \(decision == nevr_serverdb_token_wait::Decision::kWait\) return;", body)
        self.assertIsNotNone(held_wait, "a pending mint must return before anything is continued")
        cont = body.find("ContinueRegistration(")
        self.assertNotEqual(cont, -1, "PollPendingToken does not continue the registration")
        self.assertLess(decide, held_wait.start(), "the decision must come before the wait return")
        self.assertLess(drop.start(), cont, "a dropped registration must not reach ContinueRegistration")

    def test_a_timeout_logs_a_warning_and_continues_with_the_timeout_cause_and_no_token(self):
        body = poll_pending_token()
        timed = re.search(r"if \(outcome == nevr_serverdb_token_wait::Outcome::kTimedOut\) \{\s*"
                          r"Log\(EchoVR::LogLevel::Warning, \"%s\", nevr_serverdb_token_wait::FormatTimedOut\(serverId, boundMs\)\.c_str\(\)\);\s*"
                          r"ContinueRegistration\(\*held, std::string\(\), nevr_serverdb_token_wait::kTimedOutReason\);\s*"
                          r"return;\s*\}", body)
        self.assertIsNotNone(timed, "the timeout branch must log FormatTimedOut at Warning, continue with the timeout cause and no token, and return")

    def test_a_token_that_did_not_come_logs_a_warning_and_keeps_the_mints_cause(self):
        body = poll_pending_token()
        none = re.search(r"if \(token\.empty\(\)\) \{\s*"
                         r"Log\(EchoVR::LogLevel::Warning, \"%s\", nevr_serverdb_token_wait::FormatNoToken\(serverId, waitedMs\)\.c_str\(\)\);\s*"
                         r"ContinueRegistration\(\*held, token, held->wait\.Reason\(\)\);\s*return;\s*\}", body)
        self.assertIsNotNone(none, "the no-token branch must log FormatNoToken at Warning and continue with the mint's reason")

    def test_a_token_that_came_logs_at_info_and_continues_with_it(self):
        body = poll_pending_token()
        self.assertRegex(body, re.compile(r"Log\(EchoVR::LogLevel::Info, \"%s\", nevr_serverdb_token_wait::FormatObtained\(serverId, waitedMs\)\.c_str\(\)\);\s*"
                                          r"ContinueRegistration\(\*held, token, std::string\(\)\);", re.S))

    def test_the_started_line_is_logged_at_info_by_the_start(self):
        self.assertRegex(registration_entry(), re.compile(
            r"Log\(EchoVR::LogLevel::Info, \"%s\",\s*nevr_serverdb_token_wait::FormatStarted\(", re.S))

    def test_the_cancel_flag_is_reset_by_the_start_and_not_by_the_continuation(self):
        self.assertIn("m_registrationCancelled.store(false", registration_entry())
        self.assertNotIn("m_registrationCancelled.store(false", request_registration())

    def test_the_start_drops_a_held_registration_before_it_clears_the_cancel_flag(self):
        body = registration_entry()
        drop = body.find("m_pendingRegistration.reset();")
        clear = body.find("m_registrationCancelled.store(false")
        self.assertNotEqual(drop, -1, "RequestRegistration keeps an earlier held registration alive while the new mint runs")
        self.assertLess(drop, clear, "the held registration must be dropped before the cancel flag is cleared")

    def test_update_polls_the_token_before_the_registration_is_sent(self):
        source = strip_comments((ROOT / "src/runtime/server/gameserver.cpp").read_text())
        body = extract_braced_function(source, "VOID GameServerLib::Update()")
        poll_token = body.find("PollPendingToken();")
        poll_registration = body.find("PollPendingRegistration();")
        self.assertNotEqual(poll_token, -1, "Update does not poll the token")
        self.assertLess(poll_token, poll_registration, "the token is continued before a held registration is sent")


class RequestRegistrationStopsWithoutARoute(unittest.TestCase):
    def test_the_route_is_chosen_by_the_tested_function(self):
        self.assertTrue("nevr_serverdb_uri::ChooseServerDbRoute(" in request_registration(),
                        "RequestRegistration does not call ChooseServerDbRoute")

    def test_the_decision_is_logged_at_info_with_the_route_name(self):
        body = request_registration()
        for needle in ('"[NEVR.GAMESERVER] serverdb route=%s ', "nevr_serverdb_uri::ServerDbRouteName(route)"):
            with self.subTest(needle=needle):
                self.assertTrue(needle in body, f"RequestRegistration lacks {needle}")

    def test_no_route_stops_the_server_before_anything_dials(self):
        body = request_registration()
        match = re.search(r"if \(route == nevr_serverdb_uri::ServerDbRoute::kNone\) \{\s*"
                          r"ServerFatal\(\"%s\", nevr_serverdb_uri::kNoServerDbUriCause\);\s*return;\s*\}", body)
        self.assertIsNotNone(match, "the kNone branch must ServerFatal with kNoServerDbUriCause and return")
        stop = match.start()
        connect = body.find("m_wsClient->Connect(")
        self.assertNotEqual(connect, -1, "RequestRegistration no longer calls m_wsClient->Connect(")
        self.assertLess(stop, connect, "the stop must come before the connection is made")

    def test_no_default_serverdb_address_is_compiled_in(self):
        for path in sorted((ROOT / "src/runtime").rglob("*.cpp")) + sorted((ROOT / "src/runtime").rglob("*.h")):
            if "tests" in path.relative_to(ROOT / "src/runtime").parts:
                continue
            with self.subTest(path=str(path.relative_to(ROOT))):
                self.assertFalse("localhost:777" in strip_comments(path.read_text(errors="replace")),
                                 "a default ServerDB address (localhost:777) is compiled in")


if __name__ == "__main__":
    unittest.main()
