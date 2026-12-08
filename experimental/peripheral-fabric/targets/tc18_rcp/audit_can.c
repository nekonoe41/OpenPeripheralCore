/* Independent host audit of unchanged upstream CAN models.
 * This harness does not claim TC18 or CAN conformance, hardware or timing.
 * Only the host port is replaced: in-process reliable delivery, explicit clock.
 */
#ifdef NDEBUG
#error "This audit requires assertions enabled (including calls inside assert)."
#endif
#include "rc_server/ep_api.h"
#include "rc_server/rcs_core.h"
#include "rc_client/rcc_core.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct rcp_port { int client; };
static struct rcp_port client_port = {1}, server_port = {0};
static const uint8_t client_mac[6] = {2,0,0,0,0,1};
static const uint8_t server_mac[6] = {2,0,0,0,0,2};
const uint8_t RCP_MAC_BROADCAST[6] = {255,255,255,255,255,255};
static rcs_t server;
static rcc_t client;
static uint64_t clock_ns = 1000000000u;
static unsigned sent_requests, reply_count;
static unsigned no_ep_for_bbid_events;
static int auto_poll = 1, capture_replies = 1;
static uint8_t last_request_payload[1500];
static uint16_t last_request_length;
struct reply {
    uint8_t evt, err, ms, mtv, type;
    uint16_t length;
    uint64_t timestamp;
    uint8_t payload[1500];
};
static struct reply replies[32];

uint64_t rcp_port_now_ns(rcp_port_t *p) { (void)p; return clock_ns; }
static uint64_t wall_now(void *p) { (void)p; return clock_ns; }
static void server_event(void *ctx, const char *fmt, va_list ap)
{
    char event[512];
    (void)ctx;
    vsnprintf(event, sizeof event, fmt, ap);
    if (strstr(event, "\"reason\":\"no EP for bbid\"")) no_ep_for_bbid_events++;
}
int rcp_port_send_to(rcp_port_t *p, const uint8_t dst[6],
                     const uint8_t *frame, uint16_t len)
{
    (void)dst;
    rcp_pdu_t decoded;
    assert(rcp_pdu_decode(frame, len, &decoded) > 0);
    if (p->client) {
        sent_requests++;
        if (decoded.n_msg) {
            last_request_length = decoded.msg[0].payload_len;
            assert(last_request_length <= sizeof last_request_payload);
            memcpy(last_request_payload, decoded.msg[0].payload, last_request_length);
        }
        rcs_on_frame_from(&server, RCP_ETHERTYPE_1722, client_mac, frame, len);
        if (auto_poll) rcs_poll(&server);
    } else {
        for (unsigned i = 0; capture_replies && i < decoded.n_msg; i++) {
            const acf_msg_t *m = &decoded.msg[i];
            assert(reply_count < sizeof replies / sizeof replies[0]);
            struct reply *r = &replies[reply_count++];
            r->evt = m->evt; r->err = m->err; r->ms = m->ms;
            r->mtv = m->mtv; r->type = m->msg_type;
            r->length = m->payload_len; r->timestamp = m->message_timestamp;
            assert(r->length <= sizeof r->payload);
            if (r->length) memcpy(r->payload, m->payload, r->length);
        }
        rcc_on_frame(&client, RCP_ETHERTYPE_1722, frame, len);
    }
    return len;
}
int rcp_port_send(rcp_port_t *p, const uint8_t *frame, uint16_t len)
{ return rcp_port_send_to(p, server_mac, frame, len); }

static void clear_replies(void) { reply_count = 0; memset(replies, 0, sizeof replies); }
static uint32_t id24(const uint8_t *p)
{ return ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void fill_payload(uint8_t *p, unsigned format, unsigned data_bytes)
{
    p[0] = (uint8_t)format; p[1] = 0; p[2] = 1; p[3] = 0x23;
    for (unsigned i = 0; i < data_bytes; i++) p[4+i] = (uint8_t)(i ^ 0xa5);
}
static void reset_model(ep_models_t *m)
{ memset(m, 0, sizeof *m); ep_models_init(m); }
static ep_rsp_t direct(ep_models_t *m, uint8_t *payload, unsigned len,
                       unsigned op, unsigned event)
{
    ep_req_t req; ep_rsp_t rsp;
    memset(&req, 0, sizeof req);
    req.ep = 9; req.bbid = RCC_BBID_CAN; req.op = (uint8_t)op;
    req.evt = (uint8_t)event; req.read_size = 1; /* model ignores it */
    req.pl = payload; req.pl_len = (uint16_t)len;
    ep_models_exec(m, EP_TYPE_CAN, &req, &rsp);
    return rsp;
}
static void start_rc5(void)
{
    rcs_env_t se; rcc_env_t ce;
    memset(&se,0,sizeof se); memset(&ce,0,sizeof ce);
    se.gptp_now = wall_now; ce.gptp_now = wall_now; se.out = server_event;
    rcs_init(&server, &server_port, server_mac, &se);
    rcc_init(&client, &client_port, client_mac, 1, &ce);
    clear_replies();
    /* Avoid accumulating configuration replies in the small audit buffer. */
    auto_poll = 1;
}
static int request_can(const uint8_t *payload, unsigned length, unsigned op,
                       unsigned event)
{
    rcp_pdu_t pdu; uint8_t wire[RCP_MAX_FRAME];
    memset(&pdu,0,sizeof pdu);
    pdu.hdr.sv = 1;
    pdu.hdr.stream_id = rcp_stream_id(client_mac, client.oper_uid);
    pdu.hdr.sequence_num = client.seq_oper++;
    pdu.n_msg = 1;
    acf_msg_t *m = &pdu.msg[0];
    m->msg_type = ACF_MSG_TYPE_ABB; m->byte_bus_id = RCC_BBID_CAN;
    m->op = (uint8_t)op; m->evt = (uint8_t)event;
    m->transaction_num = ++client.tnum;
    m->payload = payload; m->payload_len = (uint16_t)length;
    m->read_size = (uint16_t)length;
    int n = rcp_pdu_encode(&pdu,wire,sizeof wire);
    assert(n > 0);
    return rcp_port_send_to(&client_port,server_mac,wire,(uint16_t)n);
}
static void command(const char *s)
{ clear_replies(); assert(rcc_command(&client,s)==1); }

int main(void)
{
    ep_models_t model;
    uint8_t payload[100];
    ep_rsp_t rsp;
    printf("{\"case\":\"build\",\"request_cap\":%u,\"response_cap\":%u}\n",
           (unsigned)RCS_REQ_PL_MAX,(unsigned)EP_RSP_MAX);

    /* Generic ACF codec preserves CAN application bytes including non-quadlets. */
    for (unsigned n=0;n<=64;n++) {
        rcp_pdu_t in,out; uint8_t wire[RCP_MAX_FRAME];
        memset(&in,0,sizeof in); fill_payload(payload,2,n);
        in.n_msg=1; in.hdr.sv=1;
        in.msg[0].msg_type=ACF_MSG_TYPE_ABB;
        in.msg[0].byte_bus_id=RCC_BBID_CAN;
        in.msg[0].payload=payload; in.msg[0].payload_len=(uint16_t)(4+n);
        int size=rcp_pdu_encode(&in,wire,sizeof wire);
        assert(size>0 && rcp_pdu_decode(wire,(uint16_t)size,&out)>0);
        assert(out.msg[0].payload_len==4+n);
        assert(memcmp(out.msg[0].payload,payload,4+n)==0);
    }
    puts("{\"case\":\"acf_byte_roundtrip\",\"length_cases\":65,\"all_exact\":true}");

    reset_model(&model); fill_payload(payload,2,64);
    rsp=direct(&model,payload,68,0,0);
    assert(rsp.err==0 && rsp.len==68 && memcmp(rsp.data,payload,68)==0);
    printf("{\"case\":\"endpoint_direct_fd64\",\"response_bytes\":%u,\"data_bytes\":%u,\"error\":%u}\n",
           (unsigned)rsp.len,(unsigned)(rsp.len-4),(unsigned)rsp.err);
    unsigned valid_formats=0;
    for (unsigned f=0;f<8;f++) {
        reset_model(&model);fill_payload(payload,f,1);
        rsp=direct(&model,payload,5,0,0);
        assert(rsp.err==0 && rsp.data[0]==f);
        valid_formats++;
    }
    printf("{\"case\":\"formats_0_through_7\",\"accepted\":%u}\n",valid_formats);
    reset_model(&model);fill_payload(payload,0xfa,9);
    rsp=direct(&model,payload,13,0,0);
    assert(rsp.err==0 && rsp.data[0]==2 && rsp.len==13);
    printf("{\"case\":\"fd9_upper_format_bits\",\"input_format\":250,\"output_format\":%u,\"data_bytes\":%u,\"error\":%u}\n",
           (unsigned)rsp.data[0],(unsigned)(rsp.len-4),(unsigned)rsp.err);
    reset_model(&model);fill_payload(payload,0,64);
    rsp=direct(&model,payload,68,0,0);
    assert(rsp.err==0 && rsp.len==68);
    puts("{\"case\":\"classical_tag_with_64_data\",\"accepted\":true}");
    reset_model(&model);fill_payload(payload,2,65);
    rsp=direct(&model,payload,69,0,0);
    assert(rsp.err==0 && rsp.len==68);
    puts("{\"case\":\"data65\",\"returned_data_bytes\":64,\"error\":0}");

    reset_model(&model);
    ep_can_inject(&model,0x1fffffffu,payload,1);
    rsp=direct(&model,NULL,0,0,0);
    assert(rsp.err==0 && id24(rsp.data)==0xffffffu);
    printf("{\"case\":\"rx_inject_extended29\",\"injected_id\":536870911,\"returned_id\":%lu,\"format\":%u}\n",
           (unsigned long)id24(rsp.data),(unsigned)rsp.data[0]);
    reset_model(&model);
    for(unsigned i=0;i<5;i++) ep_can_inject(&model,0x100u+i,payload,1);
    assert(model.can_count==4 && model.can_rx==5);
    rsp=direct(&model,NULL,0,0,0);
    assert(rsp.err==0 && id24(rsp.data)==0x101);
    puts("{\"case\":\"rx_queue_overflow\",\"injected\":5,\"capacity\":4,\"first_returned_id\":257,\"error\":0}");
    reset_model(&model);rsp=direct(&model,NULL,0,0,0);
    assert(rsp.err==7);
    puts("{\"case\":\"empty_rx\",\"error\":7}");
    reset_model(&model);fill_payload(payload,2,4);
    rsp=direct(&model,payload,8,1,7);
    assert(rsp.err==0 && model.can_tx==0 && model.can_rx==0);
    puts("{\"case\":\"configuration_access\",\"error\":0,\"can_io_count\":0}");

    start_rc5();
    /* Autoconfig emits more than 32 replies; disable capture until complete. */
    reply_count = 0; capture_replies = 0;
    assert(rcc_command(&client,"autoconfig")==1);
    capture_replies = 1;
    assert(rcs_lifecycle(&server)==LC_RCP_CONFIGURED);
    clear_replies();
    command("can 0x123 AABBCC");
    assert(reply_count==1 && replies[0].length==7 && id24(replies[0].payload)==0x123);
    puts("{\"case\":\"upstream_scenario_can_0x123_AABBCC\",\"exact_roundtrip\":true}");
    char cmd[256];size_t used=(size_t)snprintf(cmd,sizeof cmd,"can 0x1fffffff ");
    for(unsigned i=0;i<64;i++) used+=(size_t)snprintf(cmd+used,sizeof cmd-used,"%02x",i);
    command(cmd);
    assert(last_request_length==64 && last_request_payload[0]==0);
    assert(id24(last_request_payload)==0xffffffu);
    assert(reply_count==1 && replies[0].length==64);
    puts("{\"case\":\"existing_client_extended64\",\"wire_format\":0,\"wire_id\":16777215,\"wire_data_bytes\":60}");

    fill_payload(payload,2,64);clear_replies();auto_poll=0;
    unsigned old_tx=server.ep.can_tx;
    request_can(payload,68,0,8);
    assert(server.ep.can_tx==old_tx);
    assert(server.queues[0].count==1);
    unsigned queued_payload=0;
    for(unsigned i=0;i<RCS_REQ_PER_EP;i++)
        if(server.reqs[9][i].used) queued_payload=server.reqs[9][i].pl_len;
    assert(queued_payload==(RCS_REQ_PL_MAX<68?RCS_REQ_PL_MAX:68));
    rcs_poll(&server);auto_poll=1;
    assert(reply_count==2 && replies[0].evt==15 && replies[1].evt==0);
    assert(server.ep.can_tx==old_tx+1);
    assert(replies[1].err==0 && replies[1].length==queued_payload);
    printf("{\"case\":\"actual_rcs_storage_fd64\",\"submitted_payload\":68,\"stored_payload\":%u,\"returned_data_bytes\":%u,\"error\":%u,\"ack_then_result\":true}\n",
           queued_payload,(unsigned)(replies[1].length-4),(unsigned)replies[1].err);

    /* RX data does not traverse request payload storage. Injection has no FD
     * metadata parameter, so this proves a 64-byte model RX/response path only.
     * Reassembly here checks ordered in-process response bytes, not loss/reorder. */
    fill_payload(payload,0,64);
    assert(server.ep.can_count==0);
    ep_can_inject(&server.ep,0x123,payload+4,64);
    clear_replies();request_can(NULL,0,0,0);
    unsigned expected_parts=RCS_REQ_PL_MAX<68?2:1;
    assert(reply_count==expected_parts);
    uint8_t reassembled[68];unsigned total=0;
    for(unsigned i=0;i<reply_count;i++) {
        assert(replies[i].err==0 && replies[i].evt==0);
        assert(replies[i].ms==(i+1<reply_count?1:0));
        assert(total+replies[i].length<=sizeof reassembled);
        memcpy(reassembled+total,replies[i].payload,replies[i].length);
        total+=replies[i].length;
    }
    assert(total==68 && memcmp(reassembled,payload,68)==0);
    assert(server.ep.can_count==0);
    if(expected_parts==2) assert(replies[0].length==64 && replies[1].length==4);
    else assert(replies[0].length==68);
    printf("{\"case\":\"actual_rx64_zero_payload_read\",\"data_bytes\":64,\"response_bytes\":%u,\"fragments\":%u,\"first_fragment_bytes\":%u,\"last_fragment_bytes\":%u,\"all_bytes_equal\":true,\"injection_format\":0,\"fd_metadata_proved\":false}\n",
           total,reply_count,(unsigned)replies[0].length,(unsigned)replies[reply_count-1].length);

    server.ptp_synced=1;command("tsen 9 1");
    clock_ns=2000000000u;ep_can_inject(&server.ep,0x123,payload,1);
    clock_ns=3000000000u;clear_replies();request_can(NULL,0,0,0);
    assert(reply_count==1 && replies[0].mtv==1);
    assert(replies[0].timestamp==clock_ns);
    printf("{\"case\":\"response_construction_gptp_timestamp\",\"inject_time_ns\":2000000000,\"response_construction_gptp_ns\":%llu,\"can_rx_timestamp_stored\":false}\n",
           (unsigned long long)replies[0].timestamp);

    rcs_set_profile(&server,RCS_PROFILE_RC1);
    rcc_set_profile(&client,RCP_PROFILE_RC1);
    unsigned old_sent=sent_requests;
    command("can 0x123 AABBCC");
    assert(sent_requests==old_sent);
    puts("{\"case\":\"rc1_client_unknown_bbid_after_profile_reset\",\"request_sent\":false}");
    command("bbid can 9");
    unsigned old_drop=server.drop_count, old_no_ep=no_ep_for_bbid_events;
    command("can 0x123 AABBCC");
    assert(sent_requests==old_sent+1 && reply_count==0);
    assert(server.drop_count==old_drop+1 && no_ep_for_bbid_events==old_no_ep+1);
    assert(server.ep.can_tx==0 && server.ep.can_rx==0);
    puts("{\"case\":\"rc1_manual_bbid9_default_server_map\",\"request_sent\":true,\"drop_reason\":\"no EP for bbid\",\"responses\":0,\"can_io_count\":0}");
    puts("{\"audit_observations_reproduced\":true,\"hardware_tested\":false,\"specification_conformance_proved\":false}");
    return 0;
}
