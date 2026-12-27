; 620 msgq v2 transport test object: r610_rpc.asm with QV2=1 and stubbed
; PGSP queue registers. Linked into build/rpc620.so by tests/test_rpc620.py.
bits 64
default rel
%define QV2 1
%define BMB_STEP 9
%define NV_GSP_QUEUE_HEAD0 0x110c00
%define NV_GSP_QUEUE_TAIL0 0x110c04
%define NV_GSP_MSGQ_HEAD0 0x110c80
%define NV_GSP_MSGQ_TAIL0 0x110c84
section .bss
global q_tx_write, q_rx_read
global test_head, test_tail, test_mhead, test_mtail
q_tx_write: resd 1
q_rx_read: resd 1
test_head: resd 1                       ; CPU CMDQ write pointer written to QUEUE_HEAD0
test_tail: resd 1                       ; GSP CMDQ read pointer read from QUEUE_TAIL0
test_mhead: resd 1                      ; GSP STATQ write pointer read from MSGQ_HEAD0
test_mtail: resd 1                      ; CPU STATQ read pointer written to MSGQ_TAIL0
section .text
global gpu_rd32, gpu_wr32
; gpu_rd32(edi = BAR0 offset) -> eax: the GSP-side counters the test sets.
gpu_rd32:
    cmp edi,NV_GSP_QUEUE_TAIL0
    je .tail
    cmp edi,NV_GSP_MSGQ_HEAD0
    je .mhead
    mov eax,0xffffffff
    ret
.tail:
    mov eax,[test_tail]
    ret
.mhead:
    mov eax,[test_mhead]
    ret
; gpu_wr32(edi = BAR0 offset, esi = value) -> eax = 1; records the CPU counters.
gpu_wr32:
    cmp edi,NV_GSP_QUEUE_HEAD0
    je .head
    cmp edi,NV_GSP_MSGQ_TAIL0
    je .mtail
    xor eax,eax
    ret
.head:
    mov [test_head],esi
    mov eax,1
    ret
.mtail:
    mov [test_mtail],esi
    mov eax,1
    ret
%include "drivers/nvidia_ga10x/r610_rpc.asm"
