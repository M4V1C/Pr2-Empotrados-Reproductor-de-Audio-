/*
 * riscv_csr.h -- Acceso a los CSR de maquina del Nios V e instalacion de
 * una rutina de trap propia, sin el HAL (la especificacion prohibe alt_*).
 * Proyecto II CE-1113 (P2).
 *
 * CSR usados (RISC-V Privileged Spec):
 *   mstatus [3] MIE : habilitacion GLOBAL de interrupciones en modo maquina
 *   mie     [n]     : habilitacion INDIVIDUAL; bits 0-15 estandar
 *                     (3 software, 7 timer, 11 externa), 16+ = IRQ de
 *                     plataforma: la IRQ k de Platform Designer es el bit 16+k
 *   mip     [n]     : interrupciones pendientes (solo lectura aqui)
 *   mtvec           : direccion de la rutina de trap; [1:0] = 0 modo directo
 *                     (todas las causas saltan a la misma direccion)
 *   mcause          : [31] 1 = interrupcion, 0 = excepcion; [30:0] codigo
 *   mepc            : PC al que vuelve mret
 */
#ifndef RISCV_CSR_H
#define RISCV_CSR_H

#include <stdint.h>

#define csr_read(csr) \
    ({ uint32_t v_; __asm__ volatile ("csrr %0, " #csr : "=r"(v_)); v_; })
#define csr_write(csr, v) __asm__ volatile ("csrw " #csr ", %0" :: "r"((uint32_t)(v)))
#define csr_set(csr, m)   __asm__ volatile ("csrs " #csr ", %0" :: "r"((uint32_t)(m)))
#define csr_clear(csr, m) __asm__ volatile ("csrc " #csr ", %0" :: "r"((uint32_t)(m)))

#define MSTATUS_MIE      (1u << 3)
#define MCAUSE_INTERRUPT (1u << 31)
#define MCAUSE_CODE(c)   ((c) & 0x7FFFFFFFu)
#define MIE_PLATFORM(k)  (1u << (16u + (k)))   /* IRQ k de Platform Designer */

/* Toma el control de los traps: deshabilita todo, apunta mtvec a la
 * rutina propia (modo directo) y deja mie en 0. Despues se habilitan
 * solo las IRQ que se usen y, al final, mstatus.MIE.
 * La rutina debe declararse con __attribute__((interrupt("machine"))):
 * asi GCC guarda/restaura los registros que use y termina con mret. */
static inline void trap_instalar(void (*rutina)(void))
{
    csr_clear(mstatus, MSTATUS_MIE);
    csr_write(mie, 0);
    csr_write(mtvec, (uint32_t)rutina);     /* alineada a 4: modo directo */
}

static inline void irq_global_habilitar(void)    { csr_set(mstatus, MSTATUS_MIE); }
static inline void irq_global_deshabilitar(void) { csr_clear(mstatus, MSTATUS_MIE); }

#endif /* RISCV_CSR_H */
