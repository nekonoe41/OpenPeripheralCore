#include "server_can_fd.h"

int vhrc_rcp_can_server_init(rcs_t *s, rcp_port_t *p,
                           const rcs_env_t *env, int profile)
{
    if (!s || !p || !p->initialized || p->fault ||
        (profile!=RCS_PROFILE_RC5 && profile!=RCS_PROFILE_RC1)) return VHRC_CAN_ERR_ARGUMENT;
    if (profile==RCS_PROFILE_RC1 && RCS_REQ_PL_MAX<334) return VHRC_CAN_ERR_LENGTH;
    rcs_init(s,p,p->config.local_address,env);
    if (profile==RCS_PROFILE_RC1) rcs_set_profile(s,profile);
    return p->fault ? p->fault:VHRC_CAN_OK;
}

int vhrc_rcp_can_server_step(rcs_t *s, rcp_port_t *p, uint64_t now)
{
    if (!s || !p || !p->initialized || s->port!=p) return VHRC_CAN_ERR_ARGUMENT;
    int status=vhrc_rcp_can_port_poll(p,now);
    if (status<0) return status;
    uint8_t pdu[VHRC_CAN_TRANSPORT_MAX_PDU];
    int n=vhrc_rcp_can_port_read(p,pdu,sizeof pdu);
    if (n<0) return n;
    if (n) rcs_on_frame_from(s,RCP_ETHERTYPE_1722,p->config.peer_address,pdu,(uint16_t)n);
    if (p->fault) return p->fault;
    rcs_poll(s);
    if (p->fault) return p->fault;
    return vhrc_rcp_can_port_poll(p,now);
}
