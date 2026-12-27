; BM-B structure builders (09-bmb-design sections 1.2-1.5, 2.1 B10).
; Every address written into a GPU-visible structure is a device address from
; PciIo->Map (buf_dev), never a host address (buf_host). Offsets are the Clang
; oracle's for the selected release; tests/bmb_reference.py rebuilds each
; structure from the oracle and compares bytes.

; Byte offsets inside D8 (pages): LIBOS argument page, then the LIBOS3 logs
; of REPO M1b (sizes unchanged), the RM state monitor page and the notify page.
%define D8_ARGS 0
%define D8_RMMON 195
%define D8_NOTIFY 196
%define D8_PAGES 197

; host_of / dev_of: rax = buf_host / buf_dev of buffer %1 (D1 = 0 ... D10 = 9).
%macro host_of 1
    mov rax,[buf_host+8*(%1)]
%endmacro
%macro dev_of 1
    mov rax,[buf_dev+8*(%1)]
%endmacro

; zero_buf(edi = buffer index): clear all its pages.
zero_buf:
    mov eax,edi
    lea rcx,[buf_pages]
    mov rcx,[rcx+8*rax]
    shl rcx,9                           ; qwords
    lea rdi,[buf_host]
    mov rdi,[rdi+8*rax]
    xor eax,eax
    rep stosq
    ret

; D5: radix3 over the .fwimage frames of D4 (D4 + 0x1000, contiguous in
; device space). Returns eax = 1 ok.
build_radix3:
    push rbx
    mov edi,EFI_BOOT_SERVICES_DATA
    mov esi,FRAMES*8
    lea rdx,[frame_list]
    boot_call BS_ALLOCATE_POOL
    test rax,rax
    js .fail
    mov rdi,[frame_list]
    mov rax,[buf_dev+8*D4]
    add rax,4096
    mov ecx,FRAMES
.frame:
    stosq
    add rax,4096
    dec ecx
    jnz .frame
    mov rdi,[buf_host+8*D5]
    mov esi,RADIX_PAGES*4096
    mov rdx,[buf_dev+8*D5]
    mov rcx,[frame_list]
    mov r8d,FRAMES
    call radix3_build
    mov rbx,rax
    mov rdi,[frame_list]
    boot_call BS_FREE_POOL
    xor eax,eax
    cmp rbx,RADIX_PAGES*4096
    sete al
    pop rbx
    ret
.fail:
    xor eax,eax
    pop rbx
    ret

%if BMB_FW == 620
; D12: 620 bindata. One buffer holds the radix3 pages (root, mid, leaves) at
; offset 0 and the UCODES pages after them, the layout OGKM kgspCreateRadix3
; builds (kernel_gsp.c:7781-7890). bindataArgs.radix3 points at the root and
; leaf entries point at the UCODES pages. Returns eax = 1 ok.
build_bindata_radix3:
    push rbx
    mov edi,EFI_BOOT_SERVICES_DATA
    mov esi,UCODES_FRAMES*8
    lea rdx,[frame_list]
    boot_call BS_ALLOCATE_POOL
    test rax,rax
    js .fail
    mov rdi,[frame_list]
    mov rax,[buf_dev+8*D12]
    add rax,BINDATA_DATA_OFF
    mov ecx,UCODES_FRAMES
.frame:
    stosq
    add rax,4096
    dec ecx
    jnz .frame
    mov rdi,[buf_host+8*D12]
    mov esi,BINDATA_RADIX_PAGES*4096
    mov rdx,[buf_dev+8*D12]
    mov rcx,[frame_list]
    mov r8d,UCODES_FRAMES
    call radix3_build
    mov rbx,rax
    mov rdi,[frame_list]
    boot_call BS_FREE_POOL
    xor eax,eax
    cmp rbx,BINDATA_RADIX_PAGES*4096
    sete al
    pop rbx
    ret
.fail:
    xor eax,eax
    pop rbx
    ret
%endif

; D8: LIBOS init arguments (8 log regions + RMARGS) and log buffers whose
; first qword is the put pointer, followed by one PTE per page.
build_libos:
    push rbx
    push r12
    push r13
    mov edi,D8
    call zero_buf
    lea rbx,[libos_logs]
    xor r12d,r12d                       ; region index
.log:
    movzx eax,word [rbx]                ; first page
    shl rax,12
    mov rdx,[buf_dev+8*D8]
    add rdx,rax                         ; region device address
    mov rdi,[buf_host+8*D8]
    add rdi,rax
    movzx ecx,word [rbx+2]              ; pages
    mov r13d,ecx
    mov rax,rdx
    add rdi,8
.pte:
    stosq
    add rax,4096
    dec ecx
    jnz .pte
    mov rdi,r12
    shl rdi,5
    add rdi,[buf_host+8*D8]
    lea rsi,[rbx+4]                     ; tag
    mov rcx,r13
    shl rcx,12
    call libos_region
    add rbx,LIBOS_LOG_ENTRY
    inc r12d
    cmp r12d,8
    jb .log
    mov rdi,[buf_host+8*D8]
    add rdi,8*32
    lea rsi,[k_tag_rmargs]
    mov rdx,[buf_dev+8*D9]
    mov ecx,4096
    call libos_region
    pop r13
    pop r12
    pop rbx
    ret

; D9: GSP_ARGUMENTS_CACHED. Queue region = D10 (QUEUE_PAGES pages, CMDQ
; +0x1000, STATQ +0x41000). 610 uses the v1 layout; 620 uses the v2 layout
; (magic, size, flags STACK_IN_DMEM, queue parameters including the 24-byte
; element header). 610/620 add the RM state monitor page.
build_rmargs:
    mov edi,D9
    call zero_buf
%if BMB_FW == 610
    mov rdi,[buf_host+8*D9]
    mov rsi,[buf_dev+8*D10]
    lea rdx,[zero8]
    call cached_args
    mov rdi,[buf_host+8*D9]
    mov byte [rdi+80],1                 ; bDmemStack
    mov rax,[buf_dev+8*D8]
    add rax,D8_RMMON*4096
    mov [rdi+120],rax                   ; rmStateMonitorBufferArgs.pa
    mov qword [rdi+128],4096            ; rmStateMonitorBufferArgs.size
%elif BMB_FW == 620
    mov rdi,[buf_host+8*D9]
    mov dword [rdi+0],0x20505347        ; magic: GSP_ARGUMENTS_MAGIC_VALUE "GSP "
    mov word [rdi+4],RMARGS_BYTES       ; size: sizeof(GSP_ARGUMENTS_CACHED) = 200
    mov qword [rdi+8],2                 ; flags: GSP_ARGUMENTS_FLAG_STACK_IN_DMEM
    ; messageQueueInitArguments (offset 16)
    mov qword [rdi+16],0                ; flags: encryption off
    mov rax,[buf_dev+8*D10]
    mov [rdi+24],rax                    ; sharedMemPhysAddr
    mov qword [rdi+32],0x1000           ; cmdQueueOffset
    mov qword [rdi+40],0x41000          ; statQueueOffset
    mov dword [rdi+48],24               ; queueElementHdrSize (no encryption)
    mov dword [rdi+52],4096             ; queueElementSizeMin
    mov dword [rdi+56],65536            ; queueElementSizeMax
    mov dword [rdi+60],4                ; queueHeaderAlign
    mov dword [rdi+64],12               ; queueElementAlign (RM_PAGE_SHIFT)
    mov dword [rdi+68],QUEUE_PAGES      ; pageTableEntryCount (193)
    ; srInitArguments @80, gpuInstance @100, profilerArgs @104, sysmemHeapArgs @120 zero
    mov rax,[buf_dev+8*D8]
    add rax,D8_RMMON*4096
    mov [rdi+136],rax                   ; rmStateMonitorBufferArgs.pa
    mov qword [rdi+144],4096            ; rmStateMonitorBufferArgs.size
    mov rax,[buf_dev+8*D12]
    mov [rdi+152],rax                   ; bindataArgs.radix3 (D12 root)
    mov qword [rdi+160],UCODES_BYTES    ; bindataArgs.size
    ; vbiosOverrideArgs @168, ctxswDumpArgs @184 zero
%else
    mov rdi,[buf_host+8*D9]
    mov rax,[buf_dev+8*D10]
    mov [rdi],rax                       ; sharedMemPhysAddr
    mov dword [rdi+8],QUEUE_PAGES       ; pageTableEntryCount
    mov qword [rdi+16],0x1000           ; cmdQueueOffset
    mov qword [rdi+24],0x41000          ; statQueueOffset
    mov byte [rdi+48],1                 ; bDmemStack
%endif
    ret

; GspSystemInfo (610) into sysinfo_buf from B0 facts. REPO M1c system_info
; with bare-metal values: pciConfigMirrorBase 0x92000 (GB202), bIsPassthru 0,
; hypervisorType OS_HYPERVISOR_UNKNOWN (OGKM kernel_gsp.c:4579-4581).
%if QUEUE_PREFILL
build_sysinfo:
    lea rdi,[sysinfo_in]
    xor eax,eax
    mov ecx,128/8
    rep stosq
    lea rdi,[sysinfo_in]
    mov rax,[bar_base]
    mov [rdi+0],rax                     ; gpuPhysAddr (BAR0)
    mov rax,[bar_base+8]
    mov [rdi+8],rax                     ; gpuPhysFbAddr (BAR1)
    mov rax,[bar_base+16]
    mov [rdi+16],rax                    ; gpuPhysInstAddr (BAR2/3 register pair)
    mov rax,[location]                  ; segment
    shl rax,32
    mov rdx,[location+8]                ; bus
    shl edx,8
    or rax,rdx
    or rax,[location+16]                ; device
    mov [rdi+32],rax                    ; nvDomainBusDeviceFunc
    mov rax,[buf_dev+8*D8]
    add rax,D8_NOTIFY*4096
    mov [rdi+48],rax                    ; notifyOpSharedSurfacePhysAddr
    mov rax,0x00007ffffffff000
    mov [rdi+72],rax                    ; maxUserVa
    mov dword [rdi+80],0x00092000       ; pciConfigMirrorBase
    mov dword [rdi+84],0x00001000       ; pciConfigMirrorSize
    mov eax,[cfg_id]
    mov [rdi+88],eax                    ; PCIDeviceID
    mov eax,[cfg_subsys]
    mov [rdi+92],eax                    ; PCISubDeviceID
    movzx eax,byte [cfg_class]
    mov [rdi+96],eax                    ; PCIRevisionID
    mov byte [rdi+101],1                ; bFlrSupported
    mov dword [rdi+104],4               ; hypervisorType = OS_HYPERVISOR_UNKNOWN
    mov qword [rdi+108],4096            ; hostPageSize
    lea rdi,[sysinfo_buf]
    lea rsi,[sysinfo_in]
    call system_info
    mov qword [sysinfo_buf+112],1       ; clPdbProperties: PCIE_CONFIG_ACCESSIBLE
    mov eax,[pcie_linkcap]
    mov [sysinfo_buf+900],eax           ; pcieConfigReg.linkCap
    mov eax,[pcie_devctl2]
    mov [sysinfo_buf+940],eax           ; pf0DeviceControl2Reg
    ret
%endif

; D10: page table (one PTE per page, device addresses) and the CMDQ header.
; 610 QUEUE_PREFILL: SET_SYSTEM_INFO (72) and SET_REGISTRY (73) are queued
; before the COT. 620: the GMCAPI GSP_INIT request is built into slot 0 and
; published by B8 after GSP links the STATQ. Returns eax = 1 ok.
build_queues:
    mov edi,D10
    call zero_buf
    mov rdi,[buf_host+8*D10]
    mov rax,[buf_dev+8*D10]
    mov ecx,QUEUE_PAGES
.pte:
    stosq
    add rax,4096
    dec ecx
    jnz .pte
    mov rdi,[buf_host+8*D10]
    add rdi,0x1000
    call queue_init
    mov dword [tx_seq],0
    mov dword [rpc_seq],0
    mov dword [gmc_seq],1
%if BMB_FW == 620
    call build_gsp_init
    ret
%elif QUEUE_PREFILL
    call build_sysinfo
    lea rsi,[sysinfo_buf]
    mov edx,SYSTEM_BYTES
    mov ecx,RPC_FN_SET_SYSTEM_INFO
    call queue_rpc
    test eax,eax
    jz .out
    lea rsi,[reg_table]
    mov edx,REG_TABLE_BYTES
    mov ecx,RPC_FN_SET_REGISTRY
    call queue_rpc
.out:
    ret
%else
    mov eax,1
    ret
%endif

%if QUEUE_PREFILL
; queue_rpc(rsi = body, edx = bytes, ecx = function): wire it with the next
; sequence numbers and push it on the CMDQ. Before GSP-RM links the STATQ the
; push uses the CMDQ's own reset RX header (REPO queue_push, null peer); after
; INIT_DONE (link_peer = 1) the STATQ is the peer. eax = slots or 0.
queue_rpc:
    lea rdi,[tx_wire]
    mov r8d,[tx_seq]
    mov r9d,[rpc_seq]
    call rpc_wire
    test rax,rax
    jz .bad
    mov [tx_len],rax
    inc dword [tx_seq]
    inc dword [rpc_seq]
    mov rdi,[buf_host+8*D10]
    add rdi,0x1000
    xor esi,esi
    cmp byte [link_peer],0
    je .push
    lea rsi,[rdi+0x40000]
.push:
    lea rdx,[tx_wire]
    mov rcx,[tx_len]
    call queue_push
    ret
.bad:
    xor eax,eax
    ret
%endif

; gsp_fw_heap_calc(edi = usable FB MiB) -> rax = gspFwHeapSize bytes.
; OG610 gsp_fw_heap.h + kernel_gsp.c:6417-6470: OS carveout + RM base
; + align_up(96 KiB * ceil(usable FB MiB / 1024), 1 MiB) + client alloc,
; clamped to the non-VGPU GH100/GB202 maximum (280 MiB). 620 adds the 55 MiB
; ucode reclaim and uses its own carveout/base/max (kernel_gsp.c:8640-8660).
gsp_fw_heap_calc:
    mov eax,edi
    add eax,1023
    shr eax,10                          ; GB = ceil(usable FB MiB / 1024)
    mov ecx,eax
    imul rcx,rcx,GSP_FW_HEAP_PER_GB
    add rcx,0xfffff
    and rcx,-0x100000                   ; align_up(96 KiB * GB, 1 MiB)
    mov rax,GSP_FW_HEAP_OS
    add rax,GSP_FW_HEAP_RM
    add rax,GSP_FW_HEAP_CLIENT
    add rax,GSP_FW_HEAP_UCODE_RECLAIM
    add rax,rcx
    mov rcx,GSP_FW_HEAP_MAX
    cmp rax,rcx
    cmova rax,rcx
    ret

; D3: GspFwWprMeta, FMC-boot form: addresses and sizes only, FMC computes the
; layout (OG610 kernel_gsp_gh100.c:304-395).
build_wpr_meta:
    mov edi,D3
    call zero_buf
    mov rdi,[buf_host+8*D3]
    mov rax,WPR_MAGIC_VALUE
    mov [rdi+0],rax                     ; magic
    mov qword [rdi+8],WPR_REVISION      ; revision
    mov rax,[buf_dev+8*D5]
    mov [rdi+16],rax                    ; sysmemAddrOfRadix3Elf
    mov qword [rdi+24],FWIMAGE_BYTES    ; sizeOfRadix3Elf
    mov rax,[buf_dev+8*D7]
    mov [rdi+32],rax                    ; sysmemAddrOfBootloader
    mov qword [rdi+40],RMBOOT_BYTES     ; sizeOfBootloader
    mov eax,[rm_desc+DESC_MONITOR_CODE_OFFSET]
    mov [rdi+48],rax                    ; bootloaderCodeOffset
    mov eax,[rm_desc+DESC_MONITOR_DATA_OFFSET]
    mov [rdi+56],rax                    ; bootloaderDataOffset
    mov eax,[rm_desc+DESC_MANIFEST_OFFSET]
    mov [rdi+64],rax                    ; bootloaderManifestOffset
    mov rax,[buf_dev+8*D6]
    mov [rdi+72],rax                    ; sysmemAddrOfSignature
    mov qword [rdi+80],SIG_BYTES        ; sizeOfSignature
    mov qword [rdi+104],NONWPR_HEAP     ; nonWprHeapSize
    mov rax,[gsp_fw_heap]
    mov [rdi+128],rax                   ; gspFwHeapSize (gsp_fw_heap_calc at B0)
    mov qword [rdi+160],FRTS_BYTES      ; frtsSize
    mov qword [rdi+192],VGA_WORKSPACE   ; vgaWorkspaceSize
    mov dword [rdi+244],PMU_RESERVED    ; pmuReservedSize
    ret

; D2: GSP_FMC_BOOT_PARAMS (88 B in 610, 80 B in 570, 256 B in 620 with the
; magic/size header and the fields at the oracle offsets).
build_fmc_params:
    mov edi,D2
    call zero_buf
    mov rdi,[buf_host+8*D2]
%if BMB_FW == 620
    mov dword [rdi+0],0x20434D46        ; magic: GSP_FMC_BOOT_PARAMS_MAGIC_VALUE "FMC "
    mov word [rdi+4],FMC_PARAMS_BYTES   ; size: 256
    mov dword [rdi+64],GSP_DMA_COHERENT ; bootGspRmParams.target
    mov dword [rdi+68],WPR_BYTES        ; bootGspRmParams.gspRmDescSize
    mov rax,[buf_dev+8*D3]
    mov [rdi+72],rax                    ; bootGspRmParams.gspRmDescOffset
    mov byte [rdi+92],1                 ; bootGspRmParams.bIsGspRmBoot
    mov byte [rdi+95],1                 ; bScrubCbcSr: GB202 coldboot scrub
    mov dword [rdi+128],GSP_DMA_COHERENT ; gspRmParams.target
    mov rax,[buf_dev+8*D8]
    mov [rdi+136],rax                   ; gspRmParams.bootArgsOffset
%else
    mov dword [rdi+8],GSP_DMA_COHERENT  ; bootGspRmParams.target
    mov dword [rdi+12],WPR_BYTES        ; bootGspRmParams.gspRmDescSize
    mov rax,[buf_dev+8*D3]
    mov [rdi+16],rax                    ; bootGspRmParams.gspRmDescOffset
    mov byte [rdi+36],1                 ; bootGspRmParams.bIsGspRmBoot
    mov dword [rdi+40],GSP_DMA_COHERENT ; gspRmParams.target
    mov rax,[buf_dev+8*D8]
    mov [rdi+48],rax                    ; gspRmParams.bootArgsOffset
%endif
    ret

; COT message (host memory only; B4 copies it into FSP EMEM): MCTP and NVDM
; headers plus the packed 860-byte NVDM_PAYLOAD_COT (section 1.3).
build_cot:
    lea rdi,[cot_msg]
    xor eax,eax
    mov ecx,COT_DWORDS
    rep stosd
    lea rdi,[cot_msg]
    mov dword [rdi+0],COT_MCTP
    mov dword [rdi+4],COT_NVDM
    mov word [rdi+8],COT_VERSION
    mov word [rdi+10],COT_PAYLOAD_BYTES
    mov rax,[buf_dev+8*D1]
    mov [rdi+12],rax                    ; gspFmcSysmemOffset
    mov eax,FRTS_VIDMEM_OFFSET
    mov [rdi+32],rax                    ; frtsVidmemOffset
    mov dword [rdi+40],FRTS_BYTES       ; frtsVidmemSize
    lea rsi,[fmc_hash]
    lea rdi,[cot_msg+44]
    mov ecx,48
    rep movsb                           ; hash384
    lea rsi,[fmc_pkey]
    lea rdi,[cot_msg+92]
    mov ecx,97
    rep movsb                           ; publicKey (97 of 384 bytes)
    lea rsi,[fmc_sig]
    lea rdi,[cot_msg+476]
    mov ecx,96
    rep movsb                           ; signature (96 of 384 bytes)
    mov rax,[buf_dev+8*D2]
    mov [cot_msg+860],rax               ; gspBootArgsSysmemOffset
    ret

%if BMB_STEP >= 7
; UNLOADING_GUEST_DRIVER (47): rpc_unloading_guest_driver_v, 8 zero bytes
; (bInPMTransition 0, bGc6Entering 0, newLevel 0; NV r535/gsp.c:330-350).
; 620 unloads with the fire-and-forget GMCAPI GSP_SUSPEND request instead.
queue_unload:
%if BMB_FW == 620
    jmp build_gsp_suspend
%else
    lea rsi,[zero8]
    mov edx,8
    mov ecx,RPC_FN_UNLOADING_GUEST_DRIVER
    jmp queue_rpc
%endif
%endif
