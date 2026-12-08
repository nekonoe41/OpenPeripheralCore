#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "vhrc_can_transport.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/can.h>
#include <linux/can/isotp.h>
#include <linux/can/raw.h>
#include <linux/if_link.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* An independent kernel ISO-TP peer over vcan only. No controller setup, real
 * CAN hardware, Ethernet/RCP decoding, application retry or vendor source. */
typedef struct {
    vhrc_can_transport transport;
    int raw_fd, failed;
    uint64_t completion_token;
    int completion_pending;
    unsigned received, completed;
    size_t received_length;
    uint8_t received_pdu[VHRC_CAN_TRANSPORT_MAX_PDU];
} fixture;

static int blocked(const char *operation)
{
    fprintf(stderr, "%s: %s\n", operation, strerror(errno));
    printf("{\"status\":\"BLOCKED\",\"reason\":\"%s\",\"errno\":%d,"
           "\"hardware_tested\":false,\"linux_isotp_interop_tested\":false}\n",
           operation, errno);
    return 77;
}

static uint64_t now_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) { perror("clock_gettime"); exit(1); }
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int require_vcan(unsigned index)
{
    /* Inspect the actual link kind; an arbitrary interface named vcan0 is not
     * sufficient permission to put test traffic on a physical CAN bus. */
    int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_ROUTE);
    if (fd < 0) return -1;
    struct { struct nlmsghdr h; struct ifinfomsg i; } request;
    memset(&request, 0, sizeof request);
    request.h.nlmsg_len = NLMSG_LENGTH(sizeof request.i);
    request.h.nlmsg_type = RTM_GETLINK;
    request.h.nlmsg_flags = NLM_F_REQUEST;
    request.h.nlmsg_seq = 1;
    request.i.ifi_index = (int)index;
    struct sockaddr_nl dst;
    memset(&dst, 0, sizeof dst); dst.nl_family = AF_NETLINK;
    if (sendto(fd, &request, request.h.nlmsg_len, 0,
               (const struct sockaddr *)&dst, sizeof dst) < 0) { close(fd); return -1; }
    struct pollfd p = {fd, POLLIN, 0};
    if (poll(&p, 1, 1000) <= 0) { close(fd); errno = ETIMEDOUT; return -1; }
    union { struct nlmsghdr align; unsigned char bytes[8192]; } buffer;
    ssize_t got = recv(fd, buffer.bytes, sizeof buffer.bytes, 0);
    close(fd);
    if (got < 0) return -1;
    int remaining = (int)got;
    for (struct nlmsghdr *h = (struct nlmsghdr *)buffer.bytes;
         NLMSG_OK(h, remaining); h = NLMSG_NEXT(h, remaining)) {
        if (h->nlmsg_type != RTM_NEWLINK) continue;
        struct ifinfomsg *info = NLMSG_DATA(h);
        if (info->ifi_index != (int)index) continue;
        int attr_len = IFLA_PAYLOAD(h);
        for (struct rtattr *a = IFLA_RTA(info); RTA_OK(a, attr_len); a = RTA_NEXT(a, attr_len)) {
            if ((a->rta_type & NLA_TYPE_MASK) != IFLA_LINKINFO) continue;
            int nested_len = RTA_PAYLOAD(a);
            for (struct rtattr *n = RTA_DATA(a); RTA_OK(n, nested_len); n = RTA_NEXT(n, nested_len))
                if ((n->rta_type & NLA_TYPE_MASK) == IFLA_INFO_KIND && RTA_PAYLOAD(n) >= 5 &&
                    !memcmp(RTA_DATA(n), "vcan", 5)) return 0;
        }
    }
    errno = ENODEV;
    return -1;
}

static int send_can_frame(void *context, const vhrc_can_frame *f, uint64_t token)
{
    fixture *x = context;
    struct canfd_frame wire;
    memset(&wire, 0, sizeof wire);
    wire.can_id = f->id | ((f->flags & VHRC_CAN_EXTENDED) ? CAN_EFF_FLAG : 0);
    wire.flags = (uint8_t)((f->flags & VHRC_CAN_BRS) ? CANFD_BRS : 0);
    wire.len = f->len;
    memcpy(wire.data, f->data, f->len);
    ssize_t wrote = write(x->raw_fd, &wire, sizeof wire);
    if (wrote < 0 && (errno == EAGAIN || errno == ENOBUFS)) return 0;
    if (wrote != (ssize_t)sizeof wire || x->completion_pending) return -1;
    x->completion_token = token;
    x->completion_pending = 1;
    return 1;
}

static void pdu_received(void *context, const uint8_t *data, size_t length)
{
    fixture *x = context;
    if (!length || length > sizeof x->received_pdu) { x->failed = 1; return; }
    ++x->received;
    x->received_length = length;
    memcpy(x->received_pdu, data, length);
}

static void transport_event(void *context, enum vhrc_can_event event, int status)
{
    fixture *x = context;
    if (event == VHRC_CAN_TX_RESULT && status == VHRC_CAN_OK) ++x->completed;
    if (status < 0) {
        fprintf(stderr, "transport event=%d status=%d\n", (int)event, status);
        x->failed = 1;
    }
}

static int pump(fixture *x)
{
    int rc = vhrc_can_transport_poll(&x->transport, now_us());
    if (rc < 0) return -1;
    if (x->completion_pending) {
        /* vcan has no physical bus completion. This is an explicit mock local
         * completion after the raw socket accepted the frame, outside send(). */
        x->completion_pending = 0;
        if (vhrc_can_transport_tx_complete(&x->transport, x->completion_token, 1, now_us()) < 0)
            return -1;
    }
    for (unsigned limit = 0; limit < 128; ++limit) {
        struct canfd_frame wire;
        ssize_t n = read(x->raw_fd, &wire, sizeof wire);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        if (n < 0 && errno == EINTR) continue;
        if (n != (ssize_t)sizeof wire || wire.len > 64 ||
            (wire.can_id & (CAN_RTR_FLAG | CAN_ERR_FLAG))) return -1;
        vhrc_can_frame f;
        memset(&f, 0, sizeof f);
        f.id = wire.can_id & CAN_EFF_MASK;
        f.flags = (uint8_t)(VHRC_CAN_FD |
            ((wire.can_id & CAN_EFF_FLAG) ? VHRC_CAN_EXTENDED : 0) |
            ((wire.flags & CANFD_BRS) ? VHRC_CAN_BRS : 0) |
            ((wire.flags & CANFD_ESI) ? VHRC_CAN_ESI : 0));
        f.len = wire.len;
        memcpy(f.data, wire.data, f.len);
        if (vhrc_can_transport_receive(&x->transport, &f, now_us()) < 0) return -1;
    }
    return x->failed ? -1 : 0;
}

static int exchange(fixture *x, int kernel_fd, size_t length, int to_kernel)
{
    uint8_t data[VHRC_CAN_TRANSPORT_MAX_PDU], got[VHRC_CAN_TRANSPORT_MAX_PDU];
    for (size_t i = 0; i < length; ++i) data[i] = (uint8_t)(i*73u + length*3u + (unsigned)to_kernel);
    unsigned old_rx = x->received, old_tx = x->completed;
    int submitted = 0, received = 0;
    uint64_t begin = now_us();
    while (now_us() - begin < 5000000u) {
        if (!submitted) {
            if (to_kernel) {
                int rc = vhrc_can_transport_submit(&x->transport, data, length, now_us());
                if (rc < 0) return -1;
                submitted = rc == VHRC_CAN_OK;
            } else {
                ssize_t n = write(kernel_fd, data, length);
                if (n == (ssize_t)length) submitted = 1;
                else if (n >= 0 || (errno != EAGAIN && errno != EINTR)) return -1;
            }
        }
        if (pump(x)) return -1;
        if (to_kernel && !received) {
            ssize_t n = read(kernel_fd, got, sizeof got);
            if (n >= 0) {
                if ((size_t)n != length || memcmp(data, got, length)) return -1;
                received = 1;
            } else if (errno != EAGAIN && errno != EINTR) return -1;
        }
        if (to_kernel && received && x->completed == old_tx+1) return 0;
        if (!to_kernel && x->received > old_rx) {
            if (x->received != old_rx+1 || x->received_length != length ||
                memcmp(data, x->received_pdu, length)) return -1;
            return 0;
        }
        struct pollfd wait_fds[2] = {{x->raw_fd, POLLIN, 0}, {kernel_fd, POLLIN, 0}};
        if (poll(wait_fds, 2, 1) < 0 && errno != EINTR) return -1;
    }
    errno = ETIMEDOUT;
    return -1;
}

int main(int argc, char **argv)
{
    if (argc != 2 || strlen(argv[1]) >= IFNAMSIZ) {
        fprintf(stderr, "usage: test_isotp_interop EXISTING_VCAN_INTERFACE\n"); return 2;
    }
    int raw = socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK, CAN_RAW);
    if (raw < 0) return blocked("CAN_RAW socket unavailable");
    int kernel = socket(PF_CAN, SOCK_DGRAM | SOCK_NONBLOCK, CAN_ISOTP);
    if (kernel < 0) { close(raw); return blocked("kernel CAN_ISOTP socket unavailable"); }
    unsigned index = if_nametoindex(argv[1]);
    if (!index || require_vcan(index)) {
        close(raw); close(kernel); return blocked("existing vcan link not verified");
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr); memcpy(ifr.ifr_name, argv[1], strlen(argv[1]));
    if (ioctl(raw, SIOCGIFMTU, &ifr) || ifr.ifr_mtu != CANFD_MTU) {
        close(raw); close(kernel); errno = EPROTONOSUPPORT; return blocked("vcan CAN FD MTU required");
    }
    int enable = 1;
    struct can_filter filter = {0x708, CAN_SFF_MASK | CAN_EFF_FLAG | CAN_RTR_FLAG};
    struct can_isotp_ll_options ll = {CANFD_MTU, 64, 0};
    struct can_isotp_fc_options fc = {3, 0xf1, 0};
    struct can_isotp_options options;
    memset(&options, 0, sizeof options);
    options.flags = CAN_ISOTP_TX_PADDING | CAN_ISOTP_RX_PADDING | CAN_ISOTP_CHK_PAD_DATA;
    options.txpad_content = options.rxpad_content = 0xcc;
    if (setsockopt(raw, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &enable, sizeof enable) ||
        setsockopt(raw, SOL_CAN_RAW, CAN_RAW_FILTER, &filter, sizeof filter) ||
        setsockopt(kernel, SOL_CAN_ISOTP, CAN_ISOTP_LL_OPTS, &ll, sizeof ll) ||
        setsockopt(kernel, SOL_CAN_ISOTP, CAN_ISOTP_RECV_FC, &fc, sizeof fc) ||
        setsockopt(kernel, SOL_CAN_ISOTP, CAN_ISOTP_OPTS, &options, sizeof options)) {
        close(raw); close(kernel); return blocked("CAN FD ISO-TP options unavailable");
    }
    struct sockaddr_can address;
    memset(&address, 0, sizeof address); address.can_family = AF_CAN; address.can_ifindex = (int)index;
    if (bind(raw, (const struct sockaddr *)&address, sizeof address)) {
        close(raw); close(kernel); return blocked("CAN_RAW vcan bind failed");
    }
    address.can_addr.tp.rx_id = 0x700; address.can_addr.tp.tx_id = 0x708;
    if (bind(kernel, (const struct sockaddr *)&address, sizeof address)) {
        close(raw); close(kernel); return blocked("CAN_ISOTP vcan bind failed");
    }
    fixture x;
    memset(&x, 0, sizeof x); x.raw_fd = raw;
    vhrc_can_config c;
    memset(&c, 0, sizeof c);
    c.tx_id = 0x700; c.rx_id = 0x708; c.max_pdu = VHRC_CAN_TRANSPORT_MAX_PDU;
    c.rx_block_size = 2; c.rx_stmin = 0xf1;
    c.pad_byte = 0xcc; c.check_padding = 1;
    c.send_timeout_us = c.fc_timeout_us = c.cf_timeout_us = 1000000;
    vhrc_can_callbacks callbacks = {&x, send_can_frame, pdu_received, transport_event};
    if (vhrc_can_transport_init(&x.transport, &c, &callbacks, now_us()) < 0) return 1;
    static const size_t sizes[] = {1,7,8,62,63,125,126,1500};
    for (unsigned direction = 0; direction < 2; ++direction)
        for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
            if (sizes[i] > VHRC_CAN_TRANSPORT_MAX_PDU || exchange(&x, kernel, sizes[i], (int)direction)) {
                fprintf(stderr, "exchange failed direction=%u length=%zu errno=%d\n", direction, sizes[i], errno);
                printf("{\"status\":\"FAILED\",\"direction_to_kernel\":%u,\"length\":%zu}\n", direction, sizes[i]);
                close(raw); close(kernel); return 1;
            }
            printf("{\"case\":\"kernel_isotp_interop\",\"direction_to_kernel\":%u,\"length\":%zu,\"exact\":true}\n", direction, sizes[i]);
        }
    close(raw); close(kernel);
    puts("{\"status\":\"PASS\",\"cases\":16,\"linux_isotp_interop_tested\":true,"
         "\"hardware_tested\":false,\"completion_model\":\"vcan_socket_acceptance\"}");
    return 0;
}
