#include "ltr303.h"

void main()
{
    init(1);
    set_active();

    while (1)
    {
        if (has_new_data())
        {
            // do something
        }
    }
}