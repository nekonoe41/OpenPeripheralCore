#include "mcu_hal/foc.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    mcu_hal_foc_t foc;
    char line[256];

    setvbuf(stdout, NULL, _IOLBF, 0);
    memset(&foc, 0, sizeof(foc));
    while (fgets(line, sizeof(line), stdin) != NULL) {
        char cmd[32];
        if (sscanf(line, "%31s", cmd) != 1) continue;

        if (strcmp(cmd, "INIT") == 0) {
            uint32_t per = 0, dt = 0;
            int32_t kp = 0, ki = 0;
            if (sscanf(line, "%*s %" SCNu32 " %" SCNu32 " %" SCNd32 " %" SCNd32,
                       &per, &dt, &kp, &ki) != 4) return 2;
            mcu_hal_status_t rc = mcu_hal_foc_init(&foc, per, dt, kp, ki);
            printf("INIT %d %" PRIu32 " %" PRIu32 " %" PRIu32 "\n",
                   (int)rc, foc.duty_u, foc.duty_v, foc.duty_w);
        } else if (strcmp(cmd, "INIT_NULL") == 0) {
            mcu_hal_status_t rc = mcu_hal_foc_init(NULL, 4000u, 80u, 0, 0);
            printf("INIT_NULL %d\n", (int)rc);
        } else if (strcmp(cmd, "STEP_NULL") == 0) {
            mcu_hal_status_t rc = mcu_hal_foc_step(&foc, NULL);
            printf("STEP_NULL %d\n", (int)rc);
        } else if (strcmp(cmd, "SET_ANGLE") == 0) {
            unsigned a = 0;
            if (sscanf(line, "%*s %u", &a) != 1) return 2;
            foc.elec_angle_u16 = (uint16_t)a;
            printf("SET_ANGLE %u\n", (unsigned)foc.elec_angle_u16);
        } else if (strcmp(cmd, "STEP") == 0) {
            int ia = 0, ib = 0, id_ref = 0, iq_ref = 0, en = 0;
            unsigned vbus = 0, astep = 0;
            if (sscanf(line, "%*s %d %d %u %d %d %u %d",
                       &ia, &ib, &vbus, &id_ref, &iq_ref, &astep, &en) != 7) return 2;
            mcu_hal_foc_input_t in;
            in.ia_q15 = (int16_t)ia;
            in.ib_q15 = (int16_t)ib;
            in.vbus_raw = (uint16_t)vbus;
            in.id_ref_q15 = (int16_t)id_ref;
            in.iq_ref_q15 = (int16_t)iq_ref;
            in.angle_step_u16 = (uint16_t)astep;
            in.enable_outputs = (en != 0);
            mcu_hal_status_t rc = mcu_hal_foc_step(&foc, &in);
            printf("STEP %d %u %d %d %" PRId32 " %" PRId32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %d\n",
                   (int)rc, (unsigned)foc.elec_angle_u16,
                   (int)foc.id_meas_q15, (int)foc.iq_meas_q15,
                   foc.pi_d.integral, foc.pi_q.integral,
                   foc.duty_u, foc.duty_v, foc.duty_w,
                   foc.fault_mask, foc.outputs_enabled ? 1 : 0);
        } else if (strcmp(cmd, "SAFE_STOP") == 0) {
            uint32_t fbit = 0;
            if (sscanf(line, "%*s %" SCNu32, &fbit) != 1) return 2;
            mcu_hal_foc_safe_stop(&foc, fbit);
            printf("SAFE_STOP %" PRIu32 " %d %" PRId32 " %" PRId32 " %" PRIu32 " %" PRIu32 " %" PRIu32 "\n",
                   foc.fault_mask, foc.outputs_enabled ? 1 : 0,
                   foc.pi_d.integral, foc.pi_q.integral,
                   foc.duty_u, foc.duty_v, foc.duty_w);
        } else {
            fprintf(stderr, "unknown cmd: %s\n", cmd);
            return 2;
        }
    }
    return 0;
}
