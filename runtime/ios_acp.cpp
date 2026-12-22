// ACP's /dev/acp_main, the device nn_acp opens in ACP_AutoInit.
//
// IOS convention for Ioctlv: the output vectors carry the request ({1, interface, 0, method, ...}),
// the input vectors receive the reply, whose first word is the nn::Result. Replies are zeroed and
// report success until each method is implemented.

#include "ios.h"
#include "runtime.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <set>

namespace {

constexpr uint32_t kDumpBytes = 0x40;
constexpr uint32_t kRequestInterface = 4, kRequestMethod = 0xC, kRequestHeader = 0x10;

void dump(const char *label, uint32_t address, uint32_t length) {
    const uint8_t *data = static_cast<const uint8_t *>(host(address));
    fprintf(stderr, "[acp]   %s len=%u:", label, length);
    for (uint32_t i = 0; i < length && i < kDumpBytes; ++i)
        fprintf(stderr, " %02x", data[i]);
    fprintf(stderr, "%s\n", length > kDumpBytes ? " ..." : "");
}

class Acp : public ios::Device {
    int32_t next_fd = 0x2000;
    uint64_t requests = 0;

public:
    int32_t open(const char *path, uint32_t mode) override {
        fprintf(stderr, "[acp] open(%s, mode=%u)\n", path, mode);
        return next_fd++;
    }

    int32_t ioctl(int32_t fd, const ios::Ioctl &request) override {
        fprintf(stderr, "[acp] ioctl(fd=%d, cmd=0x%x, in=%u, out=%u)\n", fd, request.cmd, request.in.len,
                request.out.len);
        if (request.in.len) {
            memset(host(request.in.addr), 0, request.in.len);
            st32(request.in.addr, 0);
        }
        return ios::kOk;
    }

    int32_t ioctlv(int32_t fd, const ios::Ioctlv &request) override {
        const uint64_t n = requests++;
        uint32_t iface = 0, method = 0;
        if (!request.out.empty() && request.out[0].len >= kRequestHeader) {
            const uint32_t header = request.out[0].addr;
            iface = ld32(header + kRequestInterface);
            method = ld32(header + kRequestMethod);
        }
        const uint64_t key = ((uint64_t)iface << 32) | method;
        static std::set<uint64_t> seen;
        const bool first = seen.insert(key).second;
        if (n < 60 || (n % 5000 == 0) || (first && n < 500000))
            fprintf(stderr, "[acp] ioctlv#%llu fd=%d in=%zu out=%zu iface=0x%x method=0x%x\n",
                    (unsigned long long)n, fd, request.in.size(), request.out.size(), iface, method);
        if (first) {
            for (size_t i = 0; i < request.out.size(); ++i) dump("req", request.out[i].addr, request.out[i].len);
            for (size_t i = 0; i < request.in.size(); ++i)
                fprintf(stderr, "[acp]   reply[%zu] len=%u\n", i, request.in[i].len);
        }
        for (const ios::Buffer &buffer : request.in) memset(host(buffer.addr), 0, buffer.len);
        if (!request.in.empty()) st32(request.in[0].addr, 0);

        // Unblocks menu boot poll (0x12d/0, 0x12e/0|4): byte +4 == 1 is the needed ready flag
        // (probed 4..0x1F individually; only +4 unblocks). Keep result=0.
        const bool poll = (iface == 0x12d && method == 0x0) || (iface == 0x12e && (method == 0x0 || method == 0x4));
        if (poll) {
            for (const ios::Buffer &b : request.in) {
                if (b.len > 4) ((uint8_t*)host(b.addr))[4] = 1;
            }
        }
        // 0x12e/1,2 list queries: 3 reply buffers (header, list, meta). Return count=0.
        if (iface == 0x12e && (method == 0x1 || method == 0x2)) {
            if (request.in.size() >= 1 && request.in[0].len >= 8) st32(request.in[0].addr + 4, 0); // count
        }
        // Interface 0 startup checks seen during boot.
        if (iface == 0x0 && (method == 0xca || method == 0xcf || method == 0xd2)) {
            if (!request.in.empty() && request.in[0].len >= 8) st32(request.in[0].addr + 4, 0);
        }
        // 0x12f misc queries: return count/ready = 0.
        if (iface == 0x12f && !request.in.empty() && request.in[0].len >= 8) st32(request.in[0].addr + 4, 0);
        return ios::kOk;
    }
};

const ios::Registration g_acp("/dev/acp_main", std::make_unique<Acp>());

} // namespace
