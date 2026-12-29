#include "bbc_machine_internal.h"

#include <string.h>

#define VIA_IFR_CB1 0x10u
#define VIA_IFR_CB2 0x08u

static uint8_t amx_port_b(void *ctx)
{
    return bbc_amx_port_b(&((bbc_machine_t *)ctx)->amx);
}

/* Issues the steps the driver has room for and puts the new clock levels on
 * the wires. */
void bbc_amx_service(bbc_machine_t *m)
{
    unsigned stepped = bbc_amx_poll(&m->amx,
                                    (m->uservia.ifr & VIA_IFR_CB1) != 0u,
                                    (m->uservia.ifr & VIA_IFR_CB2) != 0u);

    if (stepped & BBC_AMX_STEP_X)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB1, m->amx.cb1);
    }
    if (stepped & BBC_AMX_STEP_Y)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, m->amx.cb2);
    }
}

int bbc_machine_attach_amx(bbc_machine_t *machine)
{
    bbc_user_port_t port;

    if (machine == NULL || machine->mmc_attached != 0)
    {
        return -1;
    }
    if (machine->amx_attached == 0)
    {
        bbc_amx_init(&machine->amx);
        machine->amx_attached = 1;
    }
    machine->user_cb1_pinned = 1;
    machine->uservia.cb1_ext = machine->amx.cb1;
    bbc_user_port_sync(machine);
    memset(&port, 0, sizeof(port));
    port.ctx = machine;
    port.port_b_in = amx_port_b;
    bbc_machine_set_user_port(machine, &port);
    bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2, machine->amx.cb2);
    return 0;
}

void bbc_machine_detach_amx(bbc_machine_t *machine)
{
    if (machine != NULL && machine->amx_attached != 0)
    {
        machine->amx_attached = 0;
        machine->user_cb1_pinned = 0;
        machine->uservia.cb1_ext = 0u;
        bbc_user_port_sync(machine);
        bbc_machine_set_user_port(machine, NULL);
        bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2, 0);
    }
}

int bbc_machine_amx_attached(const bbc_machine_t *machine)
{
    return machine != NULL && machine->amx_attached != 0;
}

void bbc_machine_amx_move(bbc_machine_t *machine, int dx, int dy)
{
    if (bbc_machine_amx_attached(machine))
    {
        bbc_amx_move(&machine->amx, dx, dy);
    }
}

void bbc_machine_amx_buttons(bbc_machine_t *machine, unsigned mask)
{
    if (bbc_machine_amx_attached(machine))
    {
        bbc_amx_buttons(&machine->amx, (uint8_t)mask);
    }
}

unsigned bbc_machine_amx_held(const bbc_machine_t *machine)
{
    return bbc_machine_amx_attached(machine) ? machine->amx.buttons : 0u;
}
