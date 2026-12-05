#include <stdint.h>

#include "q35_true_cpu_less_r3_boundary.h"

int main(void)
{
    if (q35_true_cpu_less_r3_initialize() == 0u) {
        q35_true_cpu_less_r3_safe_stop();
    }

    q35_true_cpu_less_r3_idle_forever();
    return 0;
}
