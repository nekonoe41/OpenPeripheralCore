/* Same unchanged TC18 client/server exercised through two delivery paths:
 * a whole-PDU FIFO oracle and the production CAN FD port. Compare raw PDU
 * sequences per direction, application events, and explicit endpoint state.
 * Time is frozen deliberately: this is not a latency or CAN arbitration model. */
#ifdef NDEBUG
#error "Assertions must be enabled"
#endif
#include "port_can_fd.h"
#include "server_can_fd.h"
#include "rc_client/rcc_core.h"
#include "rc_server/rcs_core.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t client_mac[6] = {2,0,0,0,0,1};
static const uint8_t server_mac[6] = {2,0,0,0,0,2};
static const uint64_t now_us = 1000000;
static rcc_t client;
static rcs_t server;
static rcp_port_t ports[2];
#ifndef VHRC_RCP_SERVER_TX_SLOTS
#define VHRC_RCP_SERVER_TX_SLOTS 8
#endif
#ifndef VHRC_RCP_SERVER_RX_SLOTS
#define VHRC_RCP_SERVER_RX_SLOTS 2
#endif
/* The host client's synchronous autoconfig produces a burst. These host-only
 * queues are not proposed as a dsPIC allocation. Endpoint sizes are reported. */
static vhrc_rcp_can_packet client_tx[128], client_rx[2];
static vhrc_rcp_can_packet server_tx[VHRC_RCP_SERVER_TX_SLOTS];
static vhrc_rcp_can_packet server_rx[VHRC_RCP_SERVER_RX_SLOTS];
static unsigned pdus[2], frame_count, multiframe_firsts, max_pdu;
static unsigned command_count;
static const char *profile_name;

static uint64_t wall_now(void *ctx) { (void)ctx; return now_us * 1000u; }
static void output_event(void *ctx, const char *fmt, va_list ap)
{
    char text[4096];
    int n = vsnprintf(text, sizeof text, fmt, ap);
    assert(n >= 0 && (size_t)n < sizeof text);
    printf("{\"kind\":\"event\",\"side\":\"%s\",\"value\":%s}\n", (const char *)ctx, text);
}

#ifndef VHRC_RCP_DIRECT_REFERENCE
typedef struct {
    unsigned side;
    int pending;
    vhrc_can_frame frame;
    uint64_t token;
} mock_driver;
static mock_driver drivers[2];
static int send_frame(void *ctx, const vhrc_can_frame *frame, uint64_t token)
{
    mock_driver *d = ctx;
    if (d->pending) return 0;
    d->pending = 1;
    d->frame = *frame;
    d->token = token;
    frame_count++;
    if ((frame->data[0] >> 4) == 1u) multiframe_firsts++;
    return 1;
}
#endif

static void trace_pdu(unsigned side, const uint8_t *data, unsigned n)
{
    pdus[side]++;
    if (n > max_pdu) max_pdu = n;
    printf("{\"kind\":\"pdu\",\"side\":%u,\"hex\":\"", side);
    for (unsigned i=0; i<n; i++) printf("%02x", data[i]);
    puts("\"}");
}
static void deliver(unsigned side, const uint8_t *data, unsigned n)
{
    trace_pdu(side, data, n);
    if (side == 0) {
        rcs_on_frame_from(&server, RCP_ETHERTYPE_1722, client_mac, data, (uint16_t)n);
        rcs_poll(&server);
    } else rcc_on_frame(&client, RCP_ETHERTYPE_1722, data, (uint16_t)n);
}

static void drain(void)
{
    for (unsigned iteration=0; iteration<100000; iteration++) {
        int busy=0;
#ifdef VHRC_RCP_DIRECT_REFERENCE
        for (unsigned i=0; i<2; i++) {
            rcp_port_t *p=&ports[i];
            if (p->tx_count) {
                /* Copy before dispatch; callbacks can enqueue new responses. */
                vhrc_rcp_can_packet packet=p->config.tx_slots[p->tx_head];
                p->tx_head=(p->tx_head+1u)%p->config.tx_capacity;
                p->tx_count--;
                p->completed_pdus++;
                deliver(i,packet.bytes,packet.length);
                busy=1;
            }
        }
#else
        for (unsigned i=0; i<2; i++) {
            assert(vhrc_rcp_can_port_poll(&ports[i],now_us)>=0);
            if (drivers[i].pending) {
                vhrc_can_frame frame=drivers[i].frame;
                uint64_t token=drivers[i].token;
                drivers[i].pending=0;
                assert(vhrc_rcp_can_port_tx_complete(&ports[i],token,1,now_us)>=0);
                assert(vhrc_rcp_can_port_receive(&ports[1u-i],&frame,now_us)>=0);
                busy=1;
            }
        }
        for (unsigned i=0; i<2; i++) {
            if (i==0) {
                if (ports[1].rx_count) {
                    vhrc_rcp_can_packet *packet=&ports[1].config.rx_slots[ports[1].rx_head];
                    trace_pdu(0,packet->bytes,packet->length);
                    busy=1;
                }
                assert(vhrc_rcp_can_server_step(&server,&ports[1],now_us)>=0);
            } else {
            uint8_t pdu[VHRC_CAN_TRANSPORT_MAX_PDU];
            int n;
            while ((n=vhrc_rcp_can_port_read(&ports[1u-i],pdu,sizeof pdu))>0) {
                deliver(i,pdu,(unsigned)n);
                busy=1;
            }
            assert(n==0);
            }
            if (ports[i].tx_count || ports[i].tx_active || drivers[i].pending) busy=1;
            assert(!ports[i].fault);
        }
#endif
        if (!busy) return;
    }
    assert(!"transport failed to drain");
}

static void init_ports(void)
{
    for (unsigned i=0; i<2; i++) {
        vhrc_rcp_can_config cfg;
        memset(&cfg,0,sizeof cfg);
        cfg.transport.tx_id=i ? 0x709 : 0x701;
        cfg.transport.rx_id=i ? 0x701 : 0x709;
        cfg.transport.brs=1;
        cfg.transport.max_pdu=1500;
        cfg.transport.rx_block_size=4;
        cfg.transport.wait_frame_limit=2;
        cfg.transport.pad_byte=0xcc;
        cfg.transport.check_padding=1;
        cfg.transport.send_timeout_us=10000;
        cfg.transport.fc_timeout_us=10000;
        cfg.transport.cf_timeout_us=10000;
        memcpy(cfg.local_address,i ? server_mac:client_mac,6);
        memcpy(cfg.peer_address,i ? client_mac:server_mac,6);
        cfg.discovery_to_peer=1;
        cfg.tx_slots=i ? server_tx:client_tx;
        cfg.tx_capacity=i ? VHRC_RCP_SERVER_TX_SLOTS:128;
        cfg.rx_slots=i ? server_rx:client_rx;
        cfg.rx_capacity=i ? VHRC_RCP_SERVER_RX_SLOTS:2;
#ifdef VHRC_RCP_DIRECT_REFERENCE
        memset(&ports[i],0,sizeof ports[i]);
        ports[i].config=cfg;
        ports[i].now_us=now_us;
        ports[i].initialized=1;
#else
        drivers[i].side=i;
        cfg.driver_context=&drivers[i];
        cfg.send_frame=send_frame;
        assert(vhrc_rcp_can_port_init(&ports[i],&cfg,now_us)==VHRC_CAN_OK);
#endif
    }
}
static void command(const char *text)
{
    printf("{\"kind\":\"command\",\"text\":\"%s\"}\n",text);
    command_count++;
    assert(rcc_command(&client,text)==1);
    assert(!ports[0].fault && !ports[1].fault);
    drain();
}

int main(int argc,char **argv)
{
    int rc1=argc>1 && strcmp(argv[1],"rc1")==0;
    profile_name=rc1 ? "tc18-rc1":"tc18-rc5";
    init_ports();
    rcs_env_t se; rcc_env_t ce;
    memset(&se,0,sizeof se); memset(&ce,0,sizeof ce);
    se.ctx=(void *)"server"; se.out=output_event; se.gptp_now=wall_now;
    ce.ctx=(void *)"client"; ce.out=output_event; ce.gptp_now=wall_now;
#ifdef VHRC_RCP_DIRECT_REFERENCE
    rcs_init(&server,&ports[1],server_mac,&se);
    if (rc1) rcs_set_profile(&server,RCS_PROFILE_RC1);
#else
    assert(vhrc_rcp_can_server_init(&server,&ports[1],&se,
                                  rc1 ? RCS_PROFILE_RC1:RCS_PROFILE_RC5)==VHRC_CAN_OK);
#endif
    rcc_init(&client,&ports[0],client_mac,1,&ce);
    if (rc1) {
        rcc_set_profile(&client,RCP_PROFILE_RC1);
        command("rdmap");
        assert(client.bbid_by_type[EP_TYPE_GPIO]!=RCC_BBID_UNKNOWN);
    } else {
        command("autoconfig");
        assert(rcs_lifecycle(&server)==LC_RCP_CONFIGURED);
    }
    command("gpio 0 0x12345678");
    /* Pinned demo: RC5 exposes 24 GPIO bits; RC1 exposes 16. */
    assert(server.gpio_out==(rc1 ? 0x5678u:0x345678u));
    command("gpioread");
    command("spiid");
    command("spiwr 254 AABBCCDD");
    assert(server.ep.ee[254]==0xaa && server.ep.ee[255]==0xbb);
    assert(server.ep.ee[0]==0xcc && server.ep.ee[1]==0xdd);
    command("spird 254 4");
    command("spird 0 256");
    command("adc 2");
    command("i2c 0");
    command("pwmo 250 1000");
    /* RC1 deliberately has no mapped ADC/PWM output in this source profile.
     * Its client refusal is compared too; the test does not add an endpoint. */
    if (!rc1) assert(server.ep.pwmo_active==250 && server.ep.pwmo_period==1000);
    if (!rc1) {
        command("crcgpio 1");
        command("gpio 0 0xabcdef01");
        assert(server.gpio_out==0xcdef01u);
        command("badcrc");
        assert(server.gpio_out==0xcdef01u);
    }
    assert(pdus[0]>0 && pdus[1]>0);
    assert(ports[0].accepted_pdus==ports[0].completed_pdus);
    assert(ports[1].accepted_pdus==ports[1].completed_pdus);
#ifndef VHRC_RCP_DIRECT_REFERENCE
    assert(multiframe_firsts>0);
#endif
    printf("{\"kind\":\"state\",\"profile\":\"%s\",\"commands\":%u,"
           "\"gpio_out\":%lu,\"spi_transfers\":%lu,\"pwm_active\":%u,\"pwm_period\":%u,"
           "\"request_pdus\":%u,\"response_pdus\":%u,\"max_pdu\":%u,"
           "\"requests_executed\":%lu,\"queue_overflows\":%lu}\n",
           profile_name,command_count,(unsigned long)server.gpio_out,
           (unsigned long)server.ep.spi_transfers,(unsigned)server.ep.pwmo_active,
           (unsigned)server.ep.pwmo_period,pdus[0],pdus[1],max_pdu,
           (unsigned long)server.requests_executed,(unsigned long)server.queue_overflows);
    printf("{\"kind\":\"host_layout\",\"rcs_bytes\":%lu,\"rcc_bytes\":%lu,"
           "\"port_bytes\":%lu,\"packet_slot_bytes\":%lu,\"endpoint_queue_bytes\":%lu,"
           "\"request_slots_per_endpoint\":%u,\"request_payload_cap\":%u}\n",
           (unsigned long)sizeof server,(unsigned long)sizeof client,
           (unsigned long)sizeof ports[0],(unsigned long)sizeof(vhrc_rcp_can_packet),
           (unsigned long)(sizeof server_tx+sizeof server_rx),
           (unsigned)RCS_REQ_PER_EP,(unsigned)RCS_REQ_PL_MAX);
    printf("{\"kind\":\"result\",\"complete\":true,\"can_frames\":%u,"
           "\"multiframe_pdus\":%u,\"time_frozen\":true,\"hardware_tested\":false}\n",
           frame_count,multiframe_firsts);
    return 0;
}
