#include "homebrew_loader.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <iterator>
#include <cstring>
#include <string_view>

namespace {
constexpr Result BadRequest = MAKERESULT(Module_Libnx, LibnxError_BadInput);
constexpr Result MissingFile = MAKERESULT(2, 1);
constexpr u32 OpenFile = 8;
constexpr u32 ReadFile = 0;
constexpr u32 GetFileSize = 4;
constexpr size_t MaxFileSessions = 8;
constexpr size_t MaxLoaderFileSize = 2 * 1024 * 1024;
constexpr u32 GetEntryType = 7;
constexpr u32 QueryPointerBufferSize = 3;
constexpr u32 RegisterExternalCode = 65000;
constexpr u32 UnregisterExternalCode = 65001;

void logLoader(const char* phase, u64 program, Result result) {
    if (auto* file = std::fopen("sdmc:/switch/dashx360switch/loader.log", "a")) {
        std::fprintf(file, "%s host=%016llX rc=0x%08X\n", phase,
                     static_cast<unsigned long long>(program), static_cast<unsigned>(result));
        std::fclose(file);
    }
}

Result readLoaderFile(const char* path, std::vector<u8>& image) {
    FILE* file = std::fopen(path, "rb");
    if (!file) return MissingFile;
    Result result = BadRequest;
    if (std::fseek(file, 0, SEEK_END) == 0) {
        const long length = std::ftell(file);
        if (length > 0 && static_cast<size_t>(length) <= MaxLoaderFileSize &&
            std::fseek(file, 0, SEEK_SET) == 0) {
            image.resize(length);
            if (std::fread(image.data(), 1, image.size(), file) == image.size()) result = 0;
        }
    }
    std::fclose(file);
    return result;
}

struct FileReadRequest {
    u32 option;
    u32 padding;
    s64 offset;
    u64 size;
};
}

bool makeHomebrewTarget(HomebrewTarget& target, const char* path) {
    const std::string_view source(path);
    if (!source.starts_with("sdmc:/switch/") || !source.ends_with(".nro") ||
        source.size() >= sizeof(target.path) || source.find_first_of("\"\r\n") != source.npos) {
        return false;
    }
    std::memcpy(target.path, source.data(), source.size());
    target.path[source.size()] = '\0';
    std::snprintf(target.arguments, sizeof(target.arguments), "\"%s\"", target.path);
    return true;
}

Result HomebrewCode::start(u64 programId, bool applet) {
    if (program || !programId) return BadRequest;
    Result result = readLoaderFile("sdmc:/switch/dashx360switch/loader/main", executable);
    logLoader("load-executable", programId, result);
    if (R_FAILED(result)) return result;
    result = readLoaderFile(applet ? "sdmc:/switch/dashx360switch/loader/applet.npdm"
                                  : "sdmc:/switch/dashx360switch/loader/application.npdm", metadata);
    logLoader("load-metadata", programId, result);
    if (R_FAILED(result)) return result;
    if (executable.size() < 4 || metadata.size() < 4 ||
        std::memcmp(executable.data(), "NSO0", 4) != 0 ||
        std::memcmp(metadata.data(), "META", 4) != 0) return BadRequest;
    result = ldrShellInitialize();
    logLoader("init-loader-service", programId, result);
    if (R_FAILED(result)) return result;
    ldrInitialized = true;
    // The returned session is private to Atmosphère's Loader service.
    result = serviceDispatchIn(ldrShellGetServiceSession(), RegisterExternalCode, programId,
        .out_handle_attrs = {{SfOutHandleAttr_HipcMove}},
        .out_handles = &session);
    logLoader(applet ? "register-applet" : "register-title", programId, result);
    if (R_FAILED(result)) return result;
    program = programId;
    result = threadCreate(&thread, [](void* context) { static_cast<HomebrewCode*>(context)->serve(); },
                          this, nullptr, 0x8000, 0x30, -2);
    logStage("create-code-worker", result);
    if (R_FAILED(result)) return result;
    result = threadStart(&thread);
    logStage("start-code-worker", result);
    if (R_FAILED(result)) threadClose(&thread);
    else threadStarted = true;
    return result;
}

HomebrewCode::~HomebrewCode() {
    stopped = true;
    if (threadStarted) {
        threadWaitForExit(&thread);
        threadClose(&thread);
    } else if (session != INVALID_HANDLE) {
        svcCloseHandle(session);
    }
    if (program) {
        const Result result = serviceDispatchIn(ldrShellGetServiceSession(), UnregisterExternalCode, program);
        logStage("unregister", result);
        flushTrace();
    }
    if (ldrInitialized) ldrShellExit();
}

void HomebrewCode::logStage(const char* phase, Result result) const {
    logLoader(phase, program, result);
}

void HomebrewCode::trace(const char* phase, Result result) {
    // Keep filesystem IPC off the code-serving thread.
    const size_t index = traceCount.load(std::memory_order_relaxed);
    if (index == std::size(traceEntries)) return;
    traceEntries[index] = {phase, result};
    traceCount.store(index + 1, std::memory_order_release);
}

void HomebrewCode::flushTrace() {
    const size_t count = traceCount.load(std::memory_order_acquire);
    while (traceWritten < count) {
        const auto& entry = traceEntries[traceWritten++];
        logStage(entry.phase, entry.result);
    }
}

void HomebrewCode::serve() {
    alignas(16) char pointerBuffer[FS_MAX_PATH]{};
    void* tls = armGetTls();
    // The root session serves IFileSystem. Child sessions serve read-only IFile objects.
    std::array<Handle, 1 + MaxFileSessions> handles{session};
    std::array<const std::vector<u8>*, handles.size()> images{};
    size_t sessionCount = 1;
    const auto closeSession = [&](size_t index) {
        svcCloseHandle(handles[index]);
        if (handles[index] == session) sessionClosed.store(true);
        --sessionCount;
        handles[index] = handles[sessionCount];
        images[index] = images[sessionCount];
    };

    while (!stopped && sessionCount) {
        HipcMetadata receiveHeader{};
        receiveHeader.num_recv_statics = HIPC_AUTO_RECV_STATIC;
        auto receive = hipcMakeRequest(tls, receiveHeader);
        receive.recv_list[0] = hipcMakeRecvStatic(pointerBuffer, sizeof(pointerBuffer));
        s32 index{};
        const Result received = svcReplyAndReceive(&index, handles.data(), sessionCount, INVALID_HANDLE, 20000000);
        if (R_VALUE(received) == KERNELRESULT(TimedOut)) continue;
        if (R_FAILED(received)) {
            trace("code-session-end", received);
            if (index < 0 || size_t(index) >= sessionCount) break;
            closeSession(index);
            continue;
        }

        const auto request = hipcParseRequest(tls);
        if (request.meta.type == CmifCommandType_Close || !request.data.data_words) {
            closeSession(index);
            continue;
        }

        const auto* command = static_cast<const CmifInHeader*>(cmifGetAlignedDataStart(request.data.data_words, tls));
        const auto* input = reinterpret_cast<const u8*>(command + 1);
        const auto* dataEnd = reinterpret_cast<const u8*>(request.data.data_words + request.meta.num_data_words);
        const auto* tlsEnd = static_cast<const u8*>(tls) + 0x100;
        Result result = BadRequest;
        const char* phase = "unexpected-code-request";
        u64 value = 0;
        u32 bytes = 0;
        Handle client = INVALID_HANDLE;
        if (input <= dataEnd && dataEnd <= tlsEnd && command->magic == CMIF_IN_HEADER_MAGIC) {
            const auto inputSize = static_cast<size_t>(dataEnd - input);
            const auto requestType = request.meta.type;
            if ((requestType == CmifCommandType_Control || requestType == CmifCommandType_ControlWithContext) &&
                command->command_id == QueryPointerBufferSize) {
                phase = "query-pointer-buffer";
                result = 0;
                value = sizeof(pointerBuffer);
                bytes = sizeof(u16);
            } else if (requestType == CmifCommandType_Request || requestType == CmifCommandType_RequestWithContext) {
                if (const auto* image = images[index]) {
                    phase = "file-request";
                    if (command->command_id == GetFileSize) {
                        value = image->size();
                        bytes = sizeof(value);
                        result = 0;
                    } else if (command->command_id == ReadFile && request.meta.num_recv_buffers == 1 &&
                               inputSize >= sizeof(FileReadRequest)) {
                        FileReadRequest read{};
                        std::memcpy(&read, input, sizeof(read));
                        const auto& buffer = request.data.recv_buffers[0];
                        if (read.offset >= 0 && read.size <= hipcGetBufferSize(&buffer)) {
                            const size_t offset = std::min<u64>(read.offset, image->size());
                            value = std::min<u64>(read.size, image->size() - offset);
                            if (value) std::memcpy(hipcGetBufferAddress(&buffer), image->data() + offset, value);
                            bytes = sizeof(value);
                            result = 0;
                        }
                    }
                } else if (request.meta.num_send_statics == 1 &&
                           (command->command_id == OpenFile || command->command_id == GetEntryType)) {
                    const auto& pointer = request.data.send_statics[0];
                    const auto length = hipcGetStaticSize(&pointer);
                    phase = "invalid-code-path";
                    if (length > 0 && length <= sizeof(pointerBuffer) && hipcGetStaticAddress(&pointer) == pointerBuffer) {
                        const auto* end = static_cast<const char*>(std::memchr(pointerBuffer, 0, length));
                        const auto name = end ? std::string_view(pointerBuffer, end) : std::string_view{};
                        const bool isMetadata = name == "/main.npdm" || name == "main.npdm";
                        if (!isMetadata && name != "/main" && name != "main") {
                            result = MissingFile;
                        } else if (command->command_id == GetEntryType) {
                            value = FsDirEntryType_File;
                            bytes = sizeof(u32);
                            result = 0;
                        } else if (inputSize >= sizeof(u32) && sessionCount < handles.size()) {
                            u32 mode{};
                            std::memcpy(&mode, input, sizeof(mode));
                            if (mode == FsOpenMode_Read) {
                                phase = isMetadata ? "open-npdm" : "open-main";
                                result = svcCreateSession(&handles[sessionCount], &client, false, 0);
                                if (R_SUCCEEDED(result)) {
                                    images[sessionCount++] = isMetadata ? &metadata : &executable;
                                }
                            }
                        }
                    }
                }
            }
        }
        if ((!images[index] || R_FAILED(result)) && result != MissingFile) trace(phase, result);

        const u32 token = input <= dataEnd && dataEnd <= tlsEnd ? command->token : 0;
        HipcMetadata replyHeader{};
        replyHeader.num_data_words = (32 + bytes + 3) / 4;
        replyHeader.num_move_handles = client != INVALID_HANDLE;
        auto response = hipcMakeRequest(tls, replyHeader);
        if (client != INVALID_HANDLE) response.move_handles[0] = client;
        auto* header = static_cast<CmifOutHeader*>(cmifGetAlignedDataStart(response.data_words, tls));
        *header = {CMIF_OUT_HEADER_MAGIC, 0, result, token};
        if (bytes) std::memcpy(header + 1, &value, bytes);
        s32 unused{};
        const auto sent = svcReplyAndReceive(&unused, nullptr, 0, handles[index], 0);
        if (R_VALUE(sent) == KERNELRESULT(ConnectionClosed)) {
            closeSession(index);
        } else if (R_FAILED(sent) && R_VALUE(sent) != KERNELRESULT(TimedOut)) {
            trace("reply-code-error", sent);
            break;
        }
    }
    while (sessionCount) closeSession(sessionCount - 1);
}
