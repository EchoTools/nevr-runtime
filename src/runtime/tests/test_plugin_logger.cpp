// #34: plugins log through plugin_logger.h; every line carries a level so it can be filtered.
// #598: once bound to a v6+ host's context, the same calls go to the host's structured log.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "nevr/broadcast.h"
#include "nevr/plugin_logger.h"

namespace {

std::string Format(const char* level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::string line = nevr::FormatPluginLog("[p]", level, fmt, args);
    va_end(args);
    return line;
}

using nevr::kPluginLogHeldLines;

NEVR_DEFINE_PLUGIN_LOG("[test_plugin]")

TEST(PluginLogger, LineIsPrefixLevelMessage) {
    EXPECT_EQ(Format("INFO", "hello %d %s", 7, "x"), "[p] INFO hello 7 x");
    EXPECT_EQ(Format("WARNING", "no args"), "[p] WARNING no args");
    EXPECT_EQ(Format("ERROR", "%s", ""), "[p] ERROR ");
}

TEST(PluginLogger, LongMessagesAreNotTruncated) {
    const std::string big(5000, 'x');
    EXPECT_EQ(Format("ERROR", "%s", big.c_str()), "[p] ERROR " + big);
}

// --- #598: bound to the host's log ---

struct HostCall {
    std::string id;
    uint32_t level = 99;
    std::string message;
    std::vector<std::pair<std::string, std::string>> fields;
};
std::vector<HostCall> g_hostCalls;

void FakeHostLog(const char* id, uint32_t level, const char* message, const NevrLogField* fields, uint32_t count) {
    HostCall call;
    call.id = id;
    call.level = level;
    call.message = message;
    for (uint32_t i = 0; i < count; ++i) call.fields.emplace_back(fields[i].key, fields[i].value);
    g_hostCalls.push_back(call);
}

NevrGameContext V6Context() {
    NevrGameContext ctx = {};
    ctx.ctx_size = sizeof(NevrGameContext);
    ctx.plugin_id = "bound-plugin";
    ctx.log = FakeHostLog;
    return ctx;
}

// Reads stderr by redirecting it to a file for the duration of `body`.
template <typename Body>
std::string CaptureStderr(Body body) {
    const char* temp = std::getenv("TEMP");
    const std::string path = std::string(temp != nullptr ? temp : ".") + "\\plugin_logger_bound_test.txt";
    EXPECT_NE(std::freopen(path.c_str(), "w", stderr), nullptr);
    body();
    std::fflush(stderr);
    std::FILE* in = std::fopen(path.c_str(), "r");
    EXPECT_NE(in, nullptr);
    char buf[512] = {};
    const std::size_t n = in != nullptr ? std::fread(buf, 1, sizeof(buf) - 1, in) : 0;
    if (in != nullptr) std::fclose(in);
    std::remove(path.c_str());
    return std::string(buf, n);
}

TEST(PluginLoggerHost, BoundCallsGoToTheHostWithIdLevelAndFields) {
    g_hostCalls.clear();
    const NevrGameContext ctx = V6Context();
    ASSERT_TRUE(PluginLogBind(&ctx));
    const std::string err = CaptureStderr([] {
        PluginLogDebug("d %d", 0);
        PluginLog("i %d", 1);
        PluginLogWarning("w %d", 2);
        PluginLogError("e %s", "three");
        PluginLogFields(NEVR_LOG_INFO, "with fields", {{"k", "v"}, {"n", "7"}});
    });
    EXPECT_EQ(err, "") << "a bound plugin must not also write to stderr";
    ASSERT_EQ(g_hostCalls.size(), 5u);
    const uint32_t levels[] = {NEVR_LOG_DEBUG, NEVR_LOG_INFO, NEVR_LOG_WARNING, NEVR_LOG_ERROR, NEVR_LOG_INFO};
    const char* messages[] = {"d 0", "i 1", "w 2", "e three", "with fields"};
    for (std::size_t i = 0; i < 5; ++i) {
        EXPECT_EQ(g_hostCalls[i].id, "bound-plugin") << i;
        EXPECT_EQ(g_hostCalls[i].level, levels[i]) << i;
        EXPECT_EQ(g_hostCalls[i].message, messages[i]) << i;
    }
    ASSERT_EQ(g_hostCalls[4].fields.size(), 2u);
    EXPECT_EQ(g_hostCalls[4].fields[0], (std::pair<std::string, std::string>("k", "v")));
    EXPECT_EQ(g_hostCalls[4].fields[1], (std::pair<std::string, std::string>("n", "7")));
    PluginLogState() = {};  // leave the shared binding as the other tests expect it
}

TEST(PluginLoggerHost, APercentInAnArgumentIsNotAFormat) {
    g_hostCalls.clear();
    const NevrGameContext ctx = V6Context();
    ASSERT_TRUE(PluginLogBind(&ctx));
    PluginLog("%s", "100%s done %n");
    ASSERT_EQ(g_hostCalls.size(), 1u);
    EXPECT_EQ(g_hostCalls[0].message, "100%s done %n");
    PluginLogState() = {};
}

TEST(PluginLoggerHost, AHostThatPredatesV6IsNotCalledThroughFieldsItDoesNotHave) {
    g_hostCalls.clear();
    NevrGameContext ctx = V6Context();
    ctx.ctx_size = static_cast<uint32_t>(offsetof(NevrGameContext, plugin_id));  // a v5 host's size
    EXPECT_FALSE(PluginLogBind(&ctx));
    const std::string err = CaptureStderr([] { PluginLogWarning("fallback %d", 5); });
    EXPECT_EQ(err, "[test_plugin] WARNING fallback 5\n");
    EXPECT_TRUE(g_hostCalls.empty());
}

TEST(PluginLoggerHost, AContextWithNoLogFunctionStaysOnStderr) {
    g_hostCalls.clear();
    NevrGameContext ctx = V6Context();
    ctx.log = nullptr;
    EXPECT_FALSE(PluginLogBind(&ctx));
    ctx = V6Context();
    ctx.plugin_id = nullptr;
    EXPECT_FALSE(PluginLogBind(&ctx));
    EXPECT_FALSE(PluginLogBind(nullptr));
    const std::string err = CaptureStderr([] { PluginLogFields(NEVR_LOG_ERROR, "unbound", {{"k", "v"}}); });
    EXPECT_EQ(err, "[test_plugin] ERROR unbound k=v\n");
}

TEST(PluginLoggerHost, RebindingToAnotherContextFollowsIt) {
    g_hostCalls.clear();
    NevrGameContext first = V6Context();
    ASSERT_TRUE(PluginLogBind(&first));
    NevrGameContext none = V6Context();
    none.log = nullptr;
    EXPECT_FALSE(PluginLogBind(&none));
    const std::string err = CaptureStderr([] { PluginLog("after unbind"); });
    EXPECT_EQ(err, "[test_plugin] INFO after unbind\n");
    EXPECT_TRUE(g_hostCalls.empty());
}

// --- lines logged before the bind are held, then written when the bind decides where they go ---

// Before a bind the lines are held (nothing reaches stderr); the bind writes them through the host, in order.
TEST(PluginLoggerHeld, LinesLoggedBeforeABindReachTheHostInOrderWhenItBinds) {
    PluginLogState() = {};
    g_hostCalls.clear();
    const std::string err = CaptureStderr([] {
        PluginLog("early %d", 1);
        PluginLogFields(NEVR_LOG_WARNING, "early fields", {{"k", "v"}});
        const NevrGameContext ctx = V6Context();
        EXPECT_TRUE(PluginLogBind(&ctx));
    });
    EXPECT_EQ(err, "") << "a bind with a host log writes the held lines through the host, not to stderr";
    ASSERT_EQ(g_hostCalls.size(), 2u);
    EXPECT_EQ(g_hostCalls[0].id, "bound-plugin");
    EXPECT_EQ(g_hostCalls[0].level, NEVR_LOG_INFO);
    EXPECT_EQ(g_hostCalls[0].message, "early 1");
    EXPECT_EQ(g_hostCalls[1].level, NEVR_LOG_WARNING);
    EXPECT_EQ(g_hostCalls[1].message, "early fields");
    ASSERT_EQ(g_hostCalls[1].fields.size(), 1u);
    EXPECT_EQ(g_hostCalls[1].fields[0], (std::pair<std::string, std::string>("k", "v")));
    PluginLog("after");
    EXPECT_EQ(g_hostCalls.size(), 3u) << "after the bind a line goes straight to the host";
    PluginLogState() = {};
}

// A held line keeps its own copy of the text: the caller's buffer may change after the call.
TEST(PluginLoggerHeld, AHeldLineKeepsItsOwnCopyOfItsText) {
    PluginLogState() = {};
    g_hostCalls.clear();
    std::string value = "first";
    PluginLogFields(NEVR_LOG_INFO, "held", {{"k", value.c_str()}});
    value[0] = 'X';
    const NevrGameContext ctx = V6Context();
    ASSERT_TRUE(PluginLogBind(&ctx));
    ASSERT_EQ(g_hostCalls.size(), 1u);
    ASSERT_EQ(g_hostCalls[0].fields.size(), 1u);
    EXPECT_EQ(g_hostCalls[0].fields[0], (std::pair<std::string, std::string>("k", "first")));
    PluginLogState() = {};
}

// Past the cap a held line is counted, not kept; the bind writes the kept lines and then the count.
TEST(PluginLoggerHeld, LinesPastTheCapAreCountedAndTheBindReportsTheCount) {
    PluginLogState() = {};
    g_hostCalls.clear();
    const std::size_t dropped = 10;
    for (std::size_t i = 0; i < kPluginLogHeldLines + dropped; ++i) PluginLog("line %zu", i);
    const NevrGameContext ctx = V6Context();
    ASSERT_TRUE(PluginLogBind(&ctx));
    ASSERT_EQ(g_hostCalls.size(), kPluginLogHeldLines + 1);
    EXPECT_EQ(g_hostCalls[kPluginLogHeldLines - 1].message, "line 255");
    EXPECT_EQ(g_hostCalls.back().level, NEVR_LOG_WARNING);
    EXPECT_EQ(g_hostCalls.back().message, "lines logged before bind were dropped (buffer full)");
    ASSERT_EQ(g_hostCalls.back().fields.size(), 1u);
    EXPECT_EQ(g_hostCalls.back().fields[0], (std::pair<std::string, std::string>("count", "10")));
    PluginLogState() = {};
}

// A bind with no host log writes the held lines to stderr, in order, behind a line that says why.
TEST(PluginLoggerHeld, WithNoHostLogTheHeldLinesGoToStderrBehindANoteThatSaysSo) {
    PluginLogState() = {};
    const std::string err = CaptureStderr([] {
        PluginLog("a %d", 1);
        PluginLogError("b");
        NevrGameContext ctx = V6Context();
        ctx.log = nullptr;
        EXPECT_FALSE(PluginLogBind(&ctx));
    });
    EXPECT_EQ(err,
              "[test_plugin] WARNING no host log function; the lines logged before bind follow on stderr\n"
              "[test_plugin] INFO a 1\n"
              "[test_plugin] ERROR b\n");
    PluginLogState() = {};
}

}  // namespace

// --- API v10: broadcaster messages (nevr/broadcast.h; docs/reference/plugin-broadcast.md) ---

static_assert(NEVR_PLUGIN_API_VERSION == 10, "broadcaster messages are API v10");
static_assert(offsetof(NevrGameContext, broadcast_listen) > offsetof(NevrGameContext, register_resources),
              "the v10 fields extend the tail, after register_resources");
static_assert(offsetof(NevrGameContext, broadcast_send) > offsetof(NevrGameContext, broadcast_listen),
              "broadcast_send follows broadcast_listen");
static_assert(offsetof(NevrGameContext, broadcast_authority_peer) > offsetof(NevrGameContext, broadcast_send),
              "broadcast_authority_peer follows broadcast_send");
static_assert(std::is_same<decltype(NevrGameContext::broadcast_listen),
                           int32_t (*)(const char*, uint64_t, NevrBroadcastHandlerFn, void*)>::value,
              "broadcast_listen has the stated signature");
static_assert(std::is_same<decltype(NevrGameContext::broadcast_send),
                           int32_t (*)(const char*, uint64_t, uint64_t, const void*, uint64_t)>::value,
              "broadcast_send has the stated signature");
static_assert(std::is_same<decltype(NevrGameContext::broadcast_authority_peer), int32_t (*)(uint64_t*)>::value,
              "broadcast_authority_peer has the stated signature");
static_assert(std::is_same<NevrBroadcastHandlerFn, void (*)(void*, uint64_t, uint64_t, const void*, uint64_t)>::value,
              "the handler has the stated signature");
static_assert(static_cast<int32_t>(NEVR_BROADCAST_OK) == 0 && static_cast<int32_t>(NEVR_BROADCAST_NOT_READY) == 1 &&
                  static_cast<int32_t>(NEVR_BROADCAST_BAD_ARGUMENT) == 2 &&
                  static_cast<int32_t>(NEVR_BROADCAST_RESERVED_TYPE) == 3 &&
                  static_cast<int32_t>(NEVR_BROADCAST_DUPLICATE_TYPE) == 4 &&
                  static_cast<int32_t>(NEVR_BROADCAST_SEND_FAILED) == 5 &&
                  static_cast<int32_t>(NEVR_BROADCAST_NOT_OFFERED) == 6,
              "the broadcast status values are the published ones");
// An Envelope of N body bytes is N + 17 bytes (nevr/broadcast.h derives it), and the host's Envelope limit is 1024.
static_assert(nevr::kBroadcastMaxBody + 17 == 1024, "the body limit is the Envelope limit less the framing");

namespace {

constexpr uint64_t kBcastType = 0x5678;
constexpr uint64_t kBcastPeer = 0x1234;
constexpr uint64_t kBcastAuthorityPeer = 0x9abc;
constexpr int32_t kBcastFakeStatus = NEVR_BROADCAST_SEND_FAILED;

struct BroadcastRecord {
    int calls = 0;
    const char* plugin_id = nullptr;
    uint64_t peer = 0;
    uint64_t type = 0;
    const void* body = nullptr;
    uint64_t size = 0;
    void* user = nullptr;
    NevrBroadcastHandlerFn handler = nullptr;
    uint64_t* authority_out = nullptr;
};
BroadcastRecord g_bcast;

int32_t FakeListen(const char* plugin_id, uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
    ++g_bcast.calls;
    g_bcast.plugin_id = plugin_id;
    g_bcast.type = type;
    g_bcast.handler = handler;
    g_bcast.user = user;
    return kBcastFakeStatus;
}

int32_t FakeSend(const char* plugin_id, uint64_t peer, uint64_t type, const void* body, uint64_t size) {
    ++g_bcast.calls;
    g_bcast.plugin_id = plugin_id;
    g_bcast.peer = peer;
    g_bcast.type = type;
    g_bcast.body = body;
    g_bcast.size = size;
    return kBcastFakeStatus;
}

int32_t FakeAuthority(uint64_t* peer) {
    ++g_bcast.calls;
    g_bcast.authority_out = peer;
    *peer = kBcastAuthorityPeer;
    return kBcastFakeStatus;
}

void FakeHandler(void* /*user*/, uint64_t /*sender_peer*/, uint64_t /*type*/, const void* /*body*/,
                 uint64_t /*size*/) {}

NevrGameContext BcastContextWithAllFields() {
    NevrGameContext ctx = {};
    ctx.ctx_size = static_cast<uint32_t>(sizeof(NevrGameContext));
    ctx.plugin_id = "bcast-plugin";
    ctx.broadcast_listen = FakeListen;
    ctx.broadcast_send = FakeSend;
    ctx.broadcast_authority_peer = FakeAuthority;
    return ctx;
}

TEST(BroadcastWrappers, NullContextIsNotOfferedAndCallsNothing) {
    g_bcast = BroadcastRecord{};
    unsigned char body = 0;
    uint64_t peer = 0;
    EXPECT_EQ(nevr::BroadcastListen(nullptr, kBcastType, FakeHandler, nullptr), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(nevr::BroadcastSend(nullptr, kBcastPeer, kBcastType, &body, sizeof body), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(nevr::BroadcastAuthorityPeer(nullptr, &peer), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(g_bcast.calls, 0);
    EXPECT_EQ(peer, 0u);
}

TEST(BroadcastWrappers, AContextThatEndsBeforeAFieldIsNotOfferedForIt) {
    g_bcast = BroadcastRecord{};
    unsigned char body = 0;
    uint64_t peer = 0;

    // ctx_size reaches broadcast_listen, and ends where broadcast_send begins.
    NevrGameContext ctx = BcastContextWithAllFields();
    ctx.ctx_size = static_cast<uint32_t>(offsetof(NevrGameContext, broadcast_send));
    EXPECT_EQ(nevr::BroadcastSend(&ctx, kBcastPeer, kBcastType, &body, sizeof body), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, &peer), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(g_bcast.calls, 0);
    EXPECT_EQ(nevr::BroadcastListen(&ctx, kBcastType, FakeHandler, nullptr), kBcastFakeStatus);
    EXPECT_EQ(g_bcast.calls, 1);
}

TEST(BroadcastWrappers, ANullFieldIsNotOfferedEvenWithAFullContext) {
    g_bcast = BroadcastRecord{};
    unsigned char body = 0;
    uint64_t peer = 0;
    NevrGameContext ctx = BcastContextWithAllFields();
    ctx.broadcast_listen = nullptr;
    ctx.broadcast_send = nullptr;
    ctx.broadcast_authority_peer = nullptr;
    EXPECT_EQ(nevr::BroadcastListen(&ctx, kBcastType, FakeHandler, nullptr), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(nevr::BroadcastSend(&ctx, kBcastPeer, kBcastType, &body, sizeof body), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, &peer), NEVR_BROADCAST_NOT_OFFERED);
    EXPECT_EQ(g_bcast.calls, 0);
}

TEST(BroadcastWrappers, ForwardsEveryArgumentAndReturnsTheHostsStatus) {
    g_bcast = BroadcastRecord{};
    NevrGameContext ctx = BcastContextWithAllFields();
    const unsigned char body[3] = {1, 2, 3};
    int marker = 0;
    EXPECT_EQ(nevr::BroadcastListen(&ctx, kBcastType, FakeHandler, &marker), kBcastFakeStatus);
    EXPECT_STREQ(g_bcast.plugin_id, "bcast-plugin");
    EXPECT_EQ(g_bcast.type, kBcastType);
    EXPECT_EQ(g_bcast.handler, FakeHandler);
    EXPECT_EQ(g_bcast.user, &marker);

    EXPECT_EQ(nevr::BroadcastSend(&ctx, kBcastPeer, kBcastType, body, sizeof body), kBcastFakeStatus);
    EXPECT_STREQ(g_bcast.plugin_id, "bcast-plugin");
    EXPECT_EQ(g_bcast.peer, kBcastPeer);
    EXPECT_EQ(g_bcast.type, kBcastType);
    EXPECT_EQ(g_bcast.body, body);
    EXPECT_EQ(g_bcast.size, sizeof body);

    uint64_t peer = 0;
    EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, &peer), kBcastFakeStatus);
    EXPECT_EQ(g_bcast.authority_out, &peer);
    EXPECT_EQ(peer, kBcastAuthorityPeer);
    EXPECT_EQ(g_bcast.calls, 3);
}

}  // namespace
