; BM-B 620 GMCAPI / NVKV builders (GSP_INIT system info, GSP_SUSPEND).
;
; 620 GSP-RM boots with a synchronous GMCAPI_CMD_GSP_INIT request carrying an
; NVKV-encoded system-info stream (gmcapi_impl.h, kernel_gsp.c:6026-6318); the
; old fire-and-forget SET_SYSTEM_INFO + SET_REGISTRY RPC prefill is gone. The
; 40-byte GMCAPI header and 24-byte msgq v2 element header sit in front of the
; NVKV stream; B8 publishes the prebuilt slot by writing NV_PGSP_QUEUE_HEAD0.
;
; NVKV instruction word (nvkv.h): bits 63:32 immediate/count, 31:28 opcode,
; 27:16 index, 15:0 key. We emit one key per instruction: IMM32 for u32,
; SEQ64 count 1 for u64, ARRAY8 for strings (all valid to nvkvDecode).

%define NVGMC_SI_PCI_DEVICE_ID                   0x0001
%define NVGMC_SI_PCI_SUB_DEVICE_ID               0x0002
%define NVGMC_SI_PCI_REVISION_ID                 0x0003
%define NVGMC_SI_PCI_CONFIG_MIRROR_BASE          0x0010
%define NVGMC_SI_PCI_CONFIG_MIRROR_SIZE          0x0011
%define NVGMC_SI_PCIE_ATOMICS_CPL_DEV_CAP_MASK   0x0020
%define NVGMC_SI_CHIPSET                         0x0030
%define NVGMC_SI_CHIPSET_L1SS_ENABLE             0x0031
%define NVGMC_SI_HYPERVISOR_TYPE                 0x0040
%define NVGMC_SI_VIRTUAL_CONFIG_BITS             0x0041
%define NVGMC_SI_PCIE_POWER_CONTROL_VALUE        0x0050
%define NVGMC_SI_PF0_DEVICE_CONTROL2_REG         0x0051
%define NVGMC_SI_PCIE_LINK_CAP                   0x0052
%define NVGMC_SI_GRID_BUILD_CSP                  0x0060
%define NVGMC_SI_HOST_ARCH                       0x0070
%define NVGMC_SI_HOST_OS_TYPE                    0x0071
%define NVGMC_SI_HOST_PAGE_SIZE                  0x0078
%define NVGMC_SI_VF_TOTAL_VFS                    0x0080
%define NVGMC_SI_VF_FIRST_VF_OFFSET              0x0081
%define NVGMC_SI_FHB_BUSINFO_REVISION_ID         0x0090
%define NVGMC_SI_CHIPSET_BUSINFO_REVISION_ID     0x0091
%define NVGMC_SI_DEFAULT_TIMEOUT_US_VGPU         0x00A0
%define NVGMC_SI_DEFAULT_TIMEOUT_US_GRAPHICS     0x00A1
%define NVGMC_SI_DEFAULT_TIMEOUT_US_COMPUTE      0x00A2
%define NVGMC_SI_PCIE_FLAGS                      0x1000
%define NVGMC_SI_PLATFORM_FLAGS                  0x1001
%define NVGMC_SI_FEATURE_FLAGS                   0x1002
%define NVGMC_SI_VF_FLAGS                        0x1003
%define NVGMC_SI_GPU_PHYS_ADDR                   0x1010
%define NVGMC_SI_GPU_PHYS_FB_ADDR                0x1011
%define NVGMC_SI_GPU_PHYS_INST_ADDR              0x1012
%define NVGMC_SI_GPU_PHYS_IO_ADDR                0x1013
%define NVGMC_SI_NV_DOMAIN_BUS_DEVICE_FUNC       0x1020
%define NVGMC_SI_SIM_ACCESS_BUF_PHYS_ADDR        0x1021
%define NVGMC_SI_NOTIFY_OP_SHARED_SURF_PHYS_ADDR 0x1022
%define NVGMC_SI_PCIE_ATOMICS_OP_MASK            0x1030
%define NVGMC_SI_CONSOLE_MEM_SIZE                0x1031
%define NVGMC_SI_MAX_USER_VA                     0x1032
%define NVGMC_SI_CL_FLAGS                        0x1033
%define NVGMC_SI_SYS_TIMER_OFFSET_NS             0x1040
%define NVGMC_SI_FHB_BUSINFO                     0x1090
%define NVGMC_SI_CHIPSET_BUSINFO                 0x1091
%define NVGMC_SI_UNSTABLE_INTERFACE_SUPPORT      0x1110
%define NVGMC_SI_REGKEY_NAME                     0x3070
%define NVGMC_SI_REGKEY_VALUE_U32                0x3071

%if BMB_FW == 620
; kv_imm32(eax = key, edx = u32 value): NVKV IMM32 instruction. r12 advances.
kv_imm32:
    mov r8d,edx
    shl r8,32
    movzx eax,ax
    or r8,rax
    mov [r12],r8
    add r12,8
    ret

; kv_u64(eax = key, rdx = u64 value): NVKV SEQ64 count 1 instruction. r12 advances.
kv_u64:
    mov r9,rdx
    mov ecx,1
    shl rcx,32
    mov r8d,0x20000000
    or rcx,r8
    movzx eax,ax
    or rcx,rax
    mov [r12],rcx
    mov [r12+8],r9
    add r12,16
    ret

; kv_bytes(eax = key, ecx = count, rsi = bytes): NVKV ARRAY8, zero padded to
; 8 bytes. r12 advances.
kv_bytes:
    mov r8d,eax
    mov r9d,ecx
    mov rcx,r9
    shl rcx,32
    mov eax,0x30000000
    or rcx,rax
    movzx eax,r8w
    or rcx,rax
    mov [r12],rcx
    add r12,8
    mov ecx,r9d
    add ecx,7
    shr ecx,3
    mov r10d,ecx
    mov rdi,r12
    xor eax,eax
    rep stosq
    mov ecx,r9d
    mov rdi,r12
    rep movsb
    mov eax,r10d
    shl rax,3
    add r12,rax
    ret

; build_gsp_init: 620 B2. Build the GMCAPI GSP_INIT request in CMDQ slot 0
; (D10 + 0x2000). Host memory only: q_tx_write becomes 1 but NV_PGSP_QUEUE_HEAD0
; stays 0 until B8 links the STATQ and publishes it. eax = 1 ok.
build_gsp_init:
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov r15,[buf_host+8*D10]
    add r15,0x2000
    mov rdi,r15
    xor eax,eax
    mov ecx,4096/8
    rep stosq
    ; msgq v2 element header (24 bytes)
    mov dword [r15+0],MCTP_MAGIC
    mov dword [r15+8],MCTP_HEADER
    mov dword [r15+12],NVDM_HEADER_GMCAPI
    mov dword [r15+20],0
    ; GMCAPI header (40 bytes)
    mov dword [r15+24],GMCAPI_CMD_GSP_INIT
    mov qword [r15+32],1                    ; sequence
    mov dword [r15+40],GMCAPI_GSP_INIT_MAX_RESP
    lea r12,[r15+64]                        ; NVKV cursor

    ; PCI identification: raw device/vendor dword, subsystem dword, revision.
    mov eax,NVGMC_SI_PCI_DEVICE_ID
    mov edx,[cfg_id]
    call kv_imm32
    mov eax,NVGMC_SI_PCI_SUB_DEVICE_ID
    mov edx,[cfg_subsys]
    call kv_imm32
    mov eax,NVGMC_SI_PCI_REVISION_ID
    movzx edx,byte [cfg_class]
    call kv_imm32

    ; PCI config mirror: removed on Blackwell+, kbif returns NO_SUCH_DOMAIN.
    mov eax,NVGMC_SI_PCI_CONFIG_MIRROR_BASE
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_PCI_CONFIG_MIRROR_SIZE
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_PCIE_ATOMICS_CPL_DEV_CAP_MASK
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_CHIPSET
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_CHIPSET_L1SS_ENABLE
    xor edx,edx
    call kv_imm32

    ; Hypervisor = OS_HYPERVISOR_UNKNOWN (4); virtual config bits 0.
    mov eax,NVGMC_SI_HYPERVISOR_TYPE
    mov edx,4
    call kv_imm32
    mov eax,NVGMC_SI_VIRTUAL_CONFIG_BITS
    xor edx,edx
    call kv_imm32

    ; PCIe power control value 0, PF0 device control 2, link cap.
    mov eax,NVGMC_SI_PCIE_POWER_CONTROL_VALUE
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_PF0_DEVICE_CONTROL2_REG
    mov edx,[pcie_devctl2]
    call kv_imm32
    mov eax,NVGMC_SI_PCIE_LINK_CAP
    mov edx,[pcie_linkcap]
    call kv_imm32

    mov eax,NVGMC_SI_GRID_BUILD_CSP
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_HOST_ARCH
    mov edx,1                               ; NVGMC_SI_HOST_ARCH_X86_64
    call kv_imm32
    mov eax,NVGMC_SI_HOST_OS_TYPE
    xor edx,edx                             ; NVGMC_SI_HOST_OS_TYPE_OTHER
    call kv_imm32
    mov eax,NVGMC_SI_HOST_PAGE_SIZE
    mov edx,4096
    call kv_imm32
    mov eax,NVGMC_SI_VF_TOTAL_VFS
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_VF_FIRST_VF_OFFSET
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_FHB_BUSINFO_REVISION_ID
    xor edx,edx
    call kv_imm32
    mov eax,NVGMC_SI_CHIPSET_BUSINFO_REVISION_ID
    xor edx,edx
    call kv_imm32

    ; Default channel timeouts the kernel sends (OGKM g_gpu_nvoc.h:907-912).
    mov eax,NVGMC_SI_DEFAULT_TIMEOUT_US_VGPU
    mov edx,1800000
    call kv_imm32
    mov eax,NVGMC_SI_DEFAULT_TIMEOUT_US_GRAPHICS
    mov edx,4000000
    call kv_imm32
    mov eax,NVGMC_SI_DEFAULT_TIMEOUT_US_COMPUTE
    mov edx,30000000
    call kv_imm32

    ; 64-bit flag words: FLR supported, everything else off (as 610 S2).
    mov eax,NVGMC_SI_PCIE_FLAGS
    mov edx,2                               ; PCIE_FLAGS_FLR_SUPPORTED
    call kv_u64
    mov eax,NVGMC_SI_PLATFORM_FLAGS
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_FEATURE_FLAGS
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_VF_FLAGS
    xor edx,edx
    call kv_u64

    ; GPU BAR physical addresses (BAR0, BAR1, BAR2, IO = 0).
    mov eax,NVGMC_SI_GPU_PHYS_ADDR
    mov rdx,[bar_base]
    call kv_u64
    mov eax,NVGMC_SI_GPU_PHYS_FB_ADDR
    mov rdx,[bar_base+8]
    call kv_u64
    mov eax,NVGMC_SI_GPU_PHYS_INST_ADDR
    mov rdx,[bar_base+16]
    call kv_u64
    mov eax,NVGMC_SI_GPU_PHYS_IO_ADDR
    xor edx,edx
    call kv_u64

    ; Domain/bus/device/function.
    mov eax,NVGMC_SI_NV_DOMAIN_BUS_DEVICE_FUNC
    mov rdx,[location]
    shl rdx,32
    mov rcx,[location+8]
    shl ecx,8
    or rdx,rcx
    or rdx,[location+16]
    call kv_u64

    mov eax,NVGMC_SI_SIM_ACCESS_BUF_PHYS_ADDR
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_NOTIFY_OP_SHARED_SURF_PHYS_ADDR
    mov rdx,[buf_dev+8*D8]
    add rdx,D8_NOTIFY*4096
    call kv_u64

    mov eax,NVGMC_SI_PCIE_ATOMICS_OP_MASK
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_CONSOLE_MEM_SIZE
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_MAX_USER_VA
    mov rdx,0x00007ffffffff000
    call kv_u64
    mov eax,NVGMC_SI_CL_FLAGS
    mov edx,1                               ; CL_FLAGS_PCIE_CONFIG_ACCESSIBLE
    call kv_u64
    mov eax,NVGMC_SI_SYS_TIMER_OFFSET_NS
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_FHB_BUSINFO
    xor edx,edx
    call kv_u64
    mov eax,NVGMC_SI_CHIPSET_BUSINFO
    xor edx,edx
    call kv_u64

    ; The kernel advertises RPC and event support (kernel_gsp.c:6260-6263).
    mov eax,NVGMC_SI_UNSTABLE_INTERFACE_SUPPORT
    mov edx,3
    call kv_imm32

    ; Registry keys: the 610 SET_REGISTRY table entries, now NVKV pairs.
    mov eax,NVGMC_SI_REGKEY_NAME
    mov ecx,20                              ; "RMSecBusResetEnable",0
    lea rsi,[reg_s0]
    call kv_bytes
    mov eax,NVGMC_SI_REGKEY_VALUE_U32
    mov edx,1
    call kv_imm32
    mov eax,NVGMC_SI_REGKEY_NAME
    mov ecx,22                              ; "RMForcePcieConfigSave",0
    lea rsi,[reg_s1]
    call kv_bytes
    mov eax,NVGMC_SI_REGKEY_VALUE_U32
    mov edx,1
    call kv_imm32
    mov eax,NVGMC_SI_REGKEY_NAME
    mov ecx,19                              ; "RMDevidCheckIgnore",0
    lea rsi,[reg_s2]
    call kv_bytes
    mov eax,NVGMC_SI_REGKEY_VALUE_U32
    mov edx,1
    call kv_imm32

    lea r14,[r15+64]
    mov rax,r12
    sub rax,r14                             ; NVKV stream bytes
    cmp rax,4096-64
    ja .bad
    mov [r15+28],eax                        ; GMCAPI header size
    lea ecx,[rax+40]
    mov [r15+16],ecx                        ; nvdmPayloadSize
    lea ecx,[rax+64]
    mov [r15+4],ecx                         ; mctpPayloadSize
    mov dword [q_tx_write],1                ; prebuilt, published at B8
    mov dword [q_rx_read],0
    mov dword [gmc_seq],2
    mov dword [gsp_init_seq],1
    mov eax,1
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; build_gsp_suspend: 620 B10. Build the fire-and-forget GMCAPI GSP_SUSPEND
; request (GmcApiGspSuspendParams.flags = 0) and push it. eax = slots or 0.
build_gsp_suspend:
    push r12
    lea rdi,[tx_wire]
    xor eax,eax
    mov ecx,72/8
    rep stosq
    lea r12,[tx_wire]
    mov dword [r12+0],MCTP_MAGIC
    mov dword [r12+8],MCTP_HEADER
    mov dword [r12+12],NVDM_HEADER_GMCAPI
    mov dword [r12+20],0
    mov dword [r12+24],GMCAPI_CMD_GSP_SUSPEND
    mov dword [r12+28],8                    ; GmcApiGspSuspendParams bytes
    mov eax,[gmc_seq]
    mov [r12+32],rax                        ; sequence
    mov dword [r12+40],0                    ; max_response_size: fire and forget
    mov qword [r12+64],0                    ; flags = 0 (normal unload)
    mov dword [r12+4],72                    ; mctpPayloadSize = 24 + 40 + 8
    mov dword [r12+16],48                   ; nvdmPayloadSize = 40 + 8
    inc dword [gmc_seq]
    mov rdi,[buf_host+8*D10]
    add rdi,0x1000
    xor esi,esi
    lea rdx,[tx_wire]
    mov ecx,72
    call queue_push
    pop r12
    ret
%endif
