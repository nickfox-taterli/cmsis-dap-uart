#include "dap_bridge.h"
#include "init.h"

int main(void)
{
    board_init();
    dap_bridge_init();

    while (1)
    {
        dap_bridge_poll();
    }
}
