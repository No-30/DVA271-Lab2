#include "ltr303.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <i2c/smbus.h>

int main()
{
    init(1);

    while (1)
    {
        if (has_new_data())
        {
            // do something
        }
    }
    return 0;
}