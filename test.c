#include <ltr303.h>

void main() {
    ltr303_init();

    // Main loop
    while (1) {
        uint16_t light_intensity = ltr303_read_light();

        delay_ms(1000);
    }
}