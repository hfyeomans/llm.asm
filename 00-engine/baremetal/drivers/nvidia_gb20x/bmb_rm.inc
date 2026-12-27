; BM-B M1 (BMB_STEP >= 8): GSP-RM objects over RPC after GSP_INIT_DONE.
;
; Steps, in order; the first failure stops the run (m_step names it):
;   1 GET_GSP_STATIC_INFO: name, FB length, internal handles, FB regions
;   2 RM_ALLOC NV01_ROOT client      M_H_CLIENT
;   3 RM_ALLOC NV01_DEVICE_0         M_H_DEVICE under the client
;   4 RM_ALLOC NV20_SUBDEVICE_0      M_H_SUBDEV under the device
;   5 RM_CONTROL GPU_GET_NAME_STRING on the subdevice (the readback)
;   6 RM_CONTROL MC_GET_ARCH_INFO, architecture must be GB200 (0x1B0)
;   7 RM_CONTROL FIFO_GET_DEVICE_INFO_TABLE, GR0 and COPY0 runlists
;   8 RM_ALLOC FERMI_VASPACE_A, externally owned (M2 sets its page directory)
;   9 RM_FREE the client (frees 3, 4 and 8), also after a failure once 2 passed
; No BAR0 write beyond W8 (the CMDQ doorbell). Then run goes on to B10 unload.
; The RPC shapes follow OG610 rpcRmApiAlloc_GSP / rpcRmApiControl_GSP /
; rpcRmApiFree_GSP (src/kernel/vgpu/rpc.c:10955-11163); the client alloc
; follows its NV0000_ALLOC_PARAMETERS WAR (rpc.c:10986-10991) and tinygrad
; init_golden_image (runtime/support/nv/ip.py:497-499, hParent 0, class 0).
; Offsets: clang on the R610 headers, q-bm/tools/oracle-out/oracle-m.json.

%define RPC_FN_FREE 10                  ; rpc_global_enums.h:20
%define RPC_FN_STATIC_INFO 65           ; rpc_global_enums.h:75
%define M_CL_ROOT 0x0                   ; cl0000.h:42 NV01_ROOT
%define M_CL_DEVICE 0x80                ; cl0080.h:36 NV01_DEVICE_0
%define M_CL_SUBDEV 0x2080              ; cl2080.h:36 NV20_SUBDEVICE_0
%define M_CL_VAS 0x90f1                 ; cl90f1.h:33 FERMI_VASPACE_A
%define M_CMD_NAME 0x20800110           ; ctrl2080gpu.h:325
%define M_CMD_ARCH 0x20801701           ; ctrl2080mc.h:61
%define M_CMD_DI 0x20801112             ; ctrl2080fifo.h:535
%define M_ARCH_GB200 0x1b0              ; ctrl2080mc.h:83
%define M_VAS_EXT 0x8                   ; nvos.h:3162 IS_EXTERNALLY_OWNED
%define M_ENG_GR0 1                     ; cl2080_notification.h:285
%define M_ENG_COPY0 9                   ; cl2080_notification.h:293
%define M_DI_TYPE 2                     ; engine_info.h:43 ENGINE_INFO_TYPE_RM_ENGINE_TYPE
%define M_DI_RUNLIST 3                  ; engine_info.h:85 ENGINE_INFO_TYPE_RUNLIST
%define M_DI_MAX 32                     ; entries per call
%if BMB_FW == 620
%define M_DI_ENTRY 108                  ; NV2080_CTRL_FIFO_DEVICE_ENTRY bytes (oracle 620)
%define M_DI_NAME 92                    ; engineName[16] in the entry
%define M_DI_BYTES 3468
%else
%define M_DI_ENTRY 100                  ; NV2080_CTRL_FIFO_DEVICE_ENTRY bytes
%define M_DI_NAME 84                    ; engineName[16] in the entry
%define M_DI_BYTES 3212
%endif
%define M_DI_ROUNDS 8                   ; at most 256 entries
%define M_NV0000_BYTES 120
%define M_NV0080_BYTES 56
%define M_VAS_BYTES 56
%define M_NAME_BYTES 68
%define M_ARCH_BYTES 16
%define M_STATIC_NAME 1352              ; gpuNameString[64]
%define M_STATIC_SHORT 1416             ; gpuShortNameString[64]
%if BMB_STEP >= 9
; S9e: an internal client (RS_CLIENT_INTERNAL_HANDLE_BASE 0xC1E00000 | 4,
; g_resserv_nvoc.h:176; serverIsClientInternal rs_server.c:2696-2702), as
; tinygrad's golden client (ip.py:547) and CPU-RM's own golden channel client
; (kernel_graphics.c:689-696). S9d on HW: on client 0xC1000001 the golden
; channel took only privilege ADMIN, and its first object alloc ended in an
; MMU fault and NV_ERR_TIMEOUT.
%define M_H_CLIENT 0xc1e00004
%else
%define M_H_CLIENT 0xc1000001
%endif
%define M_H_DEVICE 0xc1000002
%define M_H_SUBDEV 0xc1000003
%define M_H_VAS 0xc1000004
%define M_ALLOC_HDR 32                  ; rpc_gsp_rm_alloc_v: status at +16
%define M_CTL_HDR 40                    ; rpc_gsp_rm_control_v: status at +12
%define M_STEPS 9
%if BMB_STEP >= 9
%define M_TX_BYTES 0x6000               ; S9q: 40 + 0x5DE0 shadow fault buffer params (multi-slot record)
%else
%define M_TX_BYTES 4096                 ; RPC body: 40 + 3212 device-info params fit
%endif

%if BMB_FW == 620
; m_decode_static_nvkv(rsi = NVKV bytes, edx = bytes): decode the 620 GSP_INIT
; response static config into m_static. 620 no longer serves the
; GET_GSP_STATIC_INFO RPC (GSP-RM returns NV_ERR_INVALID_FUNCTION); OGKM 620
; decodes this NVKV stream instead (_kgspDecodeGspStaticInfo). Only the fields
; M1 uses are stored: FB length, regions, handles, name, BAR PDEs, WPR layout.
; eax = 1 when decoded and the FB length/region count are sane.
m_decode_static_nvkv:
    push rbx
    push r12
    push r13
    push r14
    push r15
    lea rdi,[m_static]
    xor eax,eax
    mov ecx,STATIC_BYTES/8
    rep stosq
    mov byte [m_static_ok],0
    mov rbx,rsi
    mov r12d,edx
    shr r12d,3
    jz .bad
.loop:
    test r12d,r12d
    jz .done
    mov rax,[rbx]
    add rbx,8
    dec r12d
    mov r14d,eax
    and r14d,0xffff                 ; key
    mov r15d,eax
    shr r15d,16
    and r15d,0xfff                  ; index
    mov rcx,rax
    shr rcx,32                      ; count / imm32
    mov edx,eax
    shr edx,28
    and edx,0xf                     ; opcode
    cmp edx,0
    je .imm32
    cmp edx,1
    je .seq32
    cmp edx,2
    je .seq64
    cmp edx,3
    je .array8
    cmp edx,4
    je .array32
    cmp edx,5
    je .array64
    jmp .bad
.imm32:
    mov eax,ecx
    call nvkv_u32
    jmp .loop
.seq32:
    mov r13d,ecx
    mov rax,r13
    inc rax
    shr rax,1
    mov ecx,r12d
    cmp rcx,rax
    jb .bad
    sub r12d,eax
    xor r9d,r9d
.seq32_loop:
    cmp r9d,r13d
    jae .seq32_end
    mov eax,[rbx+r9*4]
    call nvkv_u32
    inc r14d
    inc r9d
    jmp .seq32_loop
.seq32_end:
    mov rax,r13
    inc rax
    shr rax,1
    shl rax,3
    add rbx,rax
    jmp .loop
.seq64:
    mov r13d,ecx
    cmp r12d,r13d
    jb .bad
    sub r12d,r13d
    xor r9d,r9d
.seq64_loop:
    cmp r9d,r13d
    jae .seq64_end
    mov rdx,[rbx+r9*8]
    call nvkv_u64
    inc r14d
    inc r9d
    jmp .seq64_loop
.seq64_end:
    mov eax,r13d
    shl rax,3
    add rbx,rax
    jmp .loop
.array8:
    mov r13d,ecx
    mov rax,r13
    add rax,7
    shr rax,3
    mov ecx,r12d
    cmp rcx,rax
    jb .bad
    sub r12d,eax
    mov rdx,rbx
    mov ecx,r13d
    call nvkv_bytes
    mov rax,r13
    add rax,7
    shr rax,3
    shl rax,3
    add rbx,rax
    jmp .loop
.array32:
    mov r13d,ecx
    mov rax,r13
    inc rax
    shr rax,1
    mov ecx,r12d
    cmp rcx,rax
    jb .bad
    sub r12d,eax
    test r13d,r13d
    jz .array32_end
    mov eax,[rbx]
    call nvkv_u32
.array32_end:
    mov rax,r13
    inc rax
    shr rax,1
    shl rax,3
    add rbx,rax
    jmp .loop
.array64:
    mov r13d,ecx
    cmp r12d,r13d
    jb .bad
    sub r12d,r13d
    test r13d,r13d
    jz .array64_end
    mov rdx,[rbx]
    call nvkv_u64
.array64_end:
    mov eax,r13d
    shl rax,3
    add rbx,rax
    jmp .loop
.done:
    mov rax,[m_static+STATIC_FB_LENGTH]
    test rax,rax
    jz .bad
    mov eax,[m_static+STATIC_REGION_COUNT]
    test eax,eax
    jz .bad
    cmp eax,16
    ja .bad
    mov byte [m_static_ok],1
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

; nvkv_u32(eax = value, r14d = key, r15d = index): store the 32-bit fields.
nvkv_u32:
    cmp r14d,0x0010
    je .count
    cmp r14d,0x0012
    je .flags
    cmp r14d,0x0ff0
    je .client
    cmp r14d,0x0ff1
    je .device
    cmp r14d,0x0ff2
    je .subdev
    ret
.count:
    cmp eax,16
    ja .ret
    mov [m_static+STATIC_REGION_COUNT],eax
    ret
.flags:
    cmp r15d,16
    jae .ret
    imul ecx,r15d,STATIC_REGION_BYTES
    lea rdi,[m_static+STATIC_REGION_ARRAY]
    add rdi,rcx
    xor ecx,ecx
    test eax,1
    setnz cl
    mov [rdi+28],cl
    xor ecx,ecx
    test eax,2
    setnz cl
    mov [rdi+29],cl
    xor ecx,ecx
    test eax,4
    setnz cl
    mov [rdi+30],cl
    ret
.client:
    mov [m_static+STATIC_CLIENT],eax
    ret
.device:
    mov [m_static+STATIC_DEVICE],eax
    ret
.subdev:
    mov [m_static+STATIC_SUBDEVICE],eax
.ret:
    ret

; nvkv_u64(rdx = value, r14d = key, r15d = index): store the 64-bit fields.
nvkv_u64:
    cmp r14d,0x1010
    je .fblen
    cmp r14d,0x1020
    je .bar1
    cmp r14d,0x1021
    je .bar2
    cmp r14d,0x1080
    je .wpr0
    cmp r14d,0x1081
    je .wpr1
    cmp r14d,0x1011
    je .rbase
    cmp r14d,0x1012
    je .rlimit
    cmp r14d,0x1013
    je .rres
    ret
.fblen:
    mov [m_static+STATIC_FB_LENGTH],rdx
    ret
.bar1:
    mov [m_static+STATIC_BAR1_PDE],rdx
    ret
.bar2:
    mov [m_static+STATIC_BAR2_PDE],rdx
    ret
.wpr0:
    mov [m_static+STATIC_WPR_LAYOUT],rdx
    ret
.wpr1:
    mov [m_static+STATIC_WPR_LAYOUT+8],rdx
    ret
.rbase:
    cmp r15d,16
    jae .ret
    imul ecx,r15d,STATIC_REGION_BYTES
    lea rdi,[m_static+STATIC_REGION_ARRAY]
    add rdi,rcx
    mov [rdi],rdx
    ret
.rlimit:
    cmp r15d,16
    jae .ret
    imul ecx,r15d,STATIC_REGION_BYTES
    lea rdi,[m_static+STATIC_REGION_ARRAY]
    add rdi,rcx
    mov [rdi+8],rdx
    ret
.rres:
    cmp r15d,16
    jae .ret
    imul ecx,r15d,STATIC_REGION_BYTES
    lea rdi,[m_static+STATIC_REGION_ARRAY]
    add rdi,rcx
    mov [rdi+16],rdx
.ret:
    ret

; nvkv_bytes(rdx = bytes, ecx = count, r14d = key, r15d = index): strings.
nvkv_bytes:
    cmp r14d,0x2000
    je .name
    cmp r14d,0x2001
    je .short
    ret
.name:
    cmp ecx,63
    jbe .name_n
    mov ecx,63
.name_n:
    lea rdi,[m_static+M_STATIC_NAME]
    mov rsi,rdx
    rep movsb
    ret
.short:
    cmp ecx,63
    jbe .short_n
    mov ecx,63
.short_n:
    lea rdi,[m_static+M_STATIC_SHORT]
    mov rsi,rdx
    rep movsb
    ret
%endif

; m1_rm: the steps above. Sets m_ok = 1 when all passed.
m1_rm:
    push rbx
    push r12
    push r13
    mov byte [phase],0x0d
    say k_m1
    mov byte [m_step],1
%if BMB_FW == 620
    cmp byte [m_static_ok],0
    jne .static_ok
    say k_m_bad_nvkv
    mov dword [m_nv_status],0x40
    jmp .fail
.static_ok:
%else
    call m_clear
    mov edx,STATIC_BYTES
    mov ecx,RPC_FN_STATIC_INFO
    call m_rpc
    test eax,eax
    jz .fail
    lea rsi,[rx_wire+RX_BODY]
    lea rdi,[m_static]
    mov ecx,STATIC_BYTES
    rep movsb
%endif
    lea rdi,[m_static]
    mov esi,STATIC_BYTES
    lea rdx,[m_sum]
    call static_summary
    test eax,eax
    jz .bad_static
    call m_print_static

    mov byte [m_step],2
    call m_clear
    mov dword [m_tx+M_ALLOC_HDR],M_H_CLIENT     ; NV0000_ALLOC_PARAMETERS.hClient
    xor edi,edi                                 ; hParent 0
    mov esi,M_H_CLIENT
    mov edx,M_CL_ROOT
    mov ecx,M_NV0000_BYTES
    call m_alloc
    test eax,eax
    jz .fail
    mov byte [m_client_up],1

    mov byte [m_step],3
    call m_clear
    mov dword [m_tx+M_ALLOC_HDR+4],M_H_CLIENT   ; NV0080 hClientShare (tinygrad ip.py:498)
    mov edi,M_H_CLIENT
    mov esi,M_H_DEVICE
    mov edx,M_CL_DEVICE
    mov ecx,M_NV0080_BYTES
    call m_alloc
    test eax,eax
    jz .fail

    mov byte [m_step],4
    call m_clear
    mov edi,M_H_DEVICE
    mov esi,M_H_SUBDEV
    mov edx,M_CL_SUBDEV
    mov ecx,4                                   ; NV2080_ALLOC_PARAMETERS.subDeviceId 0
    call m_alloc
    test eax,eax
    jz .fail

    mov byte [m_step],5
    call m_clear
    mov edx,M_CMD_NAME
    mov ecx,M_NAME_BYTES
    call m_ctl
    test eax,eax
    jz .fail
    say k_m_name
    lea rsi,[rx_wire+RX_BODY+M_CTL_HDR+4]
    mov ecx,64
    call print_text
    lea rsi,[rx_wire+RX_BODY+M_CTL_HDR+4]
    lea rdi,[m_static+M_STATIC_NAME]
    mov ecx,64
    repe cmpsb
    lea rdi,[k_m_same]
    je .say_name
    lea rdi,[k_m_differs]
.say_name:
    call puts
    cmp byte [rx_wire+RX_BODY+M_CTL_HDR+4],0
    je .fail                                    ; empty name: no readback

    mov byte [m_step],6
    call m_clear
    mov edx,M_CMD_ARCH
    mov ecx,M_ARCH_BYTES
    call m_ctl
    test eax,eax
    jz .fail
    show k_m_arch,[rx_wire+RX_BODY+M_CTL_HDR],4
    show k_m_impl,[rx_wire+RX_BODY+M_CTL_HDR+4],2
    show k_m_rev,[rx_wire+RX_BODY+M_CTL_HDR+8],2
    say k_nl
    cmp dword [rx_wire+RX_BODY+M_CTL_HDR],M_ARCH_GB200
    jne .fail

    mov byte [m_step],7
    call m_device_info
    test eax,eax
    jz .fail

    mov byte [m_step],8
    call m_clear
    mov dword [m_tx+M_ALLOC_HDR+4],M_VAS_EXT    ; flags
    mov edi,M_H_DEVICE
    mov esi,M_H_VAS
    mov edx,M_CL_VAS
    mov ecx,M_VAS_BYTES
    call m_alloc
    test eax,eax
    jz .fail
%if BMB_STEP >= 9
    call m2_run                                 ; its result is m2_ok; the free below follows either way
%ifdef BMB_ENGINE
    call bm_engine_run                          ; M3 (gb20x_m3_bmb.inc) when m2_ok
%endif
%endif

    mov byte [m_step],9
    call m_free_client
    test eax,eax
    jz .fail
    mov byte [m_ok],1
    say k_m1_ok
    jmp .out
.bad_static:
    say k_m_bad_static
.fail:
    movzx eax,byte [m_step]
    mov [m_fail_step],al
    show k_m1_fail,eax,1
    say k_nl
    cmp byte [m_step],9
    je .out
    call m_free_client                          ; no-op before step 2 passed
.out:
%if BMB_STEP >= 9
    call m2_release                             ; arena back once the client is gone
%ifdef BMB_ENGINE
    call bm_engine_end                          ; HAL pool likewise, then the network stops
%endif
%endif
    pop r13
    pop r12
    pop rbx
    ret

; m_free_client: RM_FREE the client (and all under it) if it was allocated.
; eax = 1 freed or never allocated.
m_free_client:
    mov eax,1
    cmp byte [m_client_up],0
    je .out
    call m_clear
    mov dword [m_tx+0],M_H_CLIENT       ; NVOS00 hRoot
    mov dword [m_tx+4],0                ; hObjectParent NV01_NULL_OBJECT (rpc.c:11148)
    mov dword [m_tx+8],M_H_CLIENT       ; hObjectOld
    mov edx,16
    mov ecx,RPC_FN_FREE
    call m_rpc
    test eax,eax
    jz .out
    mov eax,[rx_wire+RX_BODY+12]             ; NVOS00 status
    call m_status
    test eax,eax
    jz .out
    mov byte [m_client_up],0
    say k_m_freed
    mov eax,1
.out:
    ret

; m_device_info: FIFO_GET_DEVICE_INFO_TABLE from baseIndex 0 in 32-entry
; rounds while bMore; one line per engine; GR0 and COPY0 runlists into
; m_rl_gr / m_rl_ce. eax = 1 when both were found.
m_device_info:
    push rbx
    push r12
    push r13
    push r14
    mov dword [m_rl_gr],-1
    mov dword [m_rl_ce],-1
    xor r13d,r13d                       ; baseIndex
    mov r14d,M_DI_ROUNDS
.round:
    call m_clear
    mov [m_tx+M_CTL_HDR],r13d
    mov edx,M_CMD_DI
    mov ecx,M_DI_BYTES
    call m_ctl
    test eax,eax
    jz .out
    mov ebx,[rx_wire+RX_BODY+M_CTL_HDR+4]    ; numEntries
    cmp ebx,M_DI_MAX
    ja .bad
    lea r12,[rx_wire+RX_BODY+M_CTL_HDR+12]   ; entries
.entry:
    test ebx,ebx
    jz .next
    mov eax,[r12+4*M_DI_TYPE]
    mov ecx,[r12+4*M_DI_RUNLIST]
    cmp eax,M_ENG_GR0
    jne .not_gr
    cmp dword [m_rl_gr],-1
    jne .not_gr
    mov [m_rl_gr],ecx
.not_gr:
    cmp eax,M_ENG_COPY0
    jne .print
    cmp dword [m_rl_ce],-1
    jne .print
    mov [m_rl_ce],ecx
.print:
    show k_m_eng,[r12+4*M_DI_TYPE],2
    show k_m_rl,[r12+4*M_DI_RUNLIST],2
    say k_space
    lea rsi,[r12+M_DI_NAME]
    mov ecx,16
    call print_text
    say k_nl
    add r12,M_DI_ENTRY
    inc r13d
    dec ebx
    jmp .entry
.next:
    cmp dword [rx_wire+RX_BODY+M_CTL_HDR+8],0    ; bMore
    je .done
    dec r14d
    jnz .round
.done:
    show k_m_rl_gr,[m_rl_gr],8
    show k_m_rl_ce,[m_rl_ce],8
    say k_nl
    xor eax,eax
    cmp dword [m_rl_gr],-1
    je .out
    cmp dword [m_rl_ce],-1
    je .out
    mov eax,1
    jmp .out
.bad:
    say k_m_bad_di
    xor eax,eax
.out:
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; m_print_static: FB length, name, internal handles, then each FB region.
m_print_static:
    push rbx
    show64 k_m_fb,[m_sum]
    say k_m_name
    lea rsi,[m_static+M_STATIC_NAME]
    mov ecx,64
    call print_text
    say k_nl
    show k_m_icli,[m_sum+24],8
    show k_m_idev,[m_sum+32],8
    show k_m_isub,[m_sum+40],8
    say k_nl
    xor ebx,ebx
.region:
    cmp ebx,[m_static+STATIC_REGION_COUNT]
    jae .out
    imul eax,ebx,STATIC_REGION_BYTES
    lea rcx,[m_static+STATIC_REGION_ARRAY]
    add rax,rcx
    push rax
    show k_m_rgn,ebx,1
    mov rax,[rsp]
    show64 k_m_base,[rax]
    mov rax,[rsp]
    show64 k_m_lim,[rax+8]
    mov rax,[rsp]
    show64 k_m_rsv,[rax+16]
    mov rax,[rsp]
    movzx eax,byte [rax+30]             ; bProtected
    show k_m_prot,eax,1
    pop rax
    say k_nl
    inc ebx
    jmp .region
.out:
    pop rbx
    ret

; m_clear: zero the RPC body buffer.
m_clear:
    lea rdi,[m_tx]
    mov ecx,M_TX_BYTES
    xor eax,eax
    rep stosb
    ret

; m_alloc(edi = hParent, esi = hObject, edx = hClass, ecx = param bytes, the
; params already at m_tx + 32): eax = 1 when rpc_result and status are 0.
m_alloc:
    mov dword [m_tx+0],M_H_CLIENT
    mov [m_tx+4],edi
    mov [m_tx+8],esi
    mov [m_tx+12],edx
    mov [m_tx+20],ecx                   ; paramsSize; status, flags 0
    show k_m_alloc,edx,4
    show k_m_h,[m_tx+8],8
    say k_nl
    mov edx,[m_tx+20]
    add edx,M_ALLOC_HDR
    mov ecx,RPC_ALLOC
    call m_rpc
    test eax,eax
    jz .out
    mov eax,[rx_wire+RX_BODY+16]
    jmp m_status
.out:
    ret

; m_ctl(edx = cmd, ecx = param bytes, params at m_tx + 40) on the subdevice:
; eax = 1 when rpc_result and status are 0; reply params at rx_wire + 88.
m_ctl:
    mov dword [m_tx+0],M_H_CLIENT
    mov dword [m_tx+4],M_H_SUBDEV
    mov [m_tx+8],edx
    mov [m_tx+16],ecx                   ; paramsSize; status, flags 0
    show k_m_ctl,edx,8
    say k_nl
    mov edx,[m_tx+16]
    add edx,M_CTL_HDR
    mov ecx,RPC_CONTROL
    call m_rpc
    test eax,eax
    jz .out
    mov eax,[rx_wire+RX_BODY+12]
    jmp m_status
.out:
    ret

; m_status(eax = NV_STATUS from the reply body): eax = 1 when 0, else
; printed and eax = 0.
m_status:
    test eax,eax
    jz .ok
    mov [m_nv_status],eax               ; before show/say clobber eax
    show k_m_status,eax,8
    say k_nl
    xor eax,eax
    ret
.ok:
    mov eax,1
    ret

; m_rpc(edx = body bytes at m_tx, ecx = function): queue, doorbell, wait 10 s
; for the reply with that function (chk_statq prints it). eax = 1 when it came
; with rpc_result 0.
m_rpc:
    push rbx
    push r12
    mov ebx,ecx
    mov r12d,edx                        ; minimum expected reply body bytes
    ; Zero rx_wire (48-byte wire+RPC header + expected body) so a short reply never sees stale bytes.
    lea rdi,[rx_wire]
    lea ecx,[r12+RX_BODY]
    cmp ecx,65536
    jbe .zlen
    mov ecx,65536
.zlen:
    xor eax,eax
    rep stosb
    mov edx,r12d
    mov ecx,ebx
%if BMB_STEP >= 9
    call gsp_log_mark                   ; host memory only
%endif
    lea rsi,[m_tx]
    call queue_rpc
    test eax,eax
    jz .not_sent
    call doorbell
    test eax,eax
    jz .not_sent
    mov [want_event],ebx
    push r12
%if BMB_STEP >= 9
    poll_until probe_chk,3000
    test eax,eax
    jnz .reply
    xor edi,edi
    call gsp_stuck                      ; 3 s snapshot, reads only, once per boot
    poll_until probe_chk,7000
%else
    poll_until probe_chk,10000
%endif
.reply:
    pop r12
    test eax,eax
    jz .timeout
    cmp byte [event_bad],0
%if BMB_STEP >= 9
    je .good
    cmp byte [phase],0x0e
    jne .bad
    mov edi,2
    call gsp_stuck                      ; S9m: fatal event in M2, reads only, once per boot
    jmp .bad
.good:
%else
    jne .bad
%endif
    mov eax,[rx_wire+RX_HDR+16]
    test eax,eax
    jnz .rpc_err
%if BMB_STEP >= 9
    ; m_rpc_anylen (set by the caller for an RPC with no output, M2 step 10
    ; SET_PAGE_DIRECTORY): rpc_result 0 is the answer. GSP-RM 610.43.02 on a
    ; GB203 (RTX PRO 4500 Blackwell) replied with the 32-byte RPC header only.
    cmp byte [m_rpc_anylen],0
    jne .len_ok
%endif
    lea eax,[r12+32]
    cmp dword [rx_wire+RX_HDR+8],eax        ; RPC header + body length
    jb .bad
    lea eax,[r12+RX_BODY]
    cmp dword [last_event_len],eax      ; actual wire bytes copied by queue_pop
    jb .bad
.len_ok:
    mov eax,1
    jmp .out
.not_sent:
    say k_m_not_sent
    jmp .bad
.timeout:
    show k_m_timeout,ebx,4
    say k_nl
%if BMB_STEP >= 9
    mov edi,1
    call gsp_stuck                      ; reads only, first time only
%endif
    jmp .bad
.rpc_err:
    mov [m_nv_status],eax
.bad:
    xor eax,eax
.out:
    pop r12
    pop rbx
    ret

; m1_summary: one line for the final screen (after log_b10_start).
m1_summary:
    cmp byte [m_ok],0
    je .fail
    say k_m1_sum_ok
    show k_m_rl_gr,[m_rl_gr],8
    show k_m_rl_ce,[m_rl_ce],8
    say k_nl
    ret
.fail:
    movzx eax,byte [m_fail_step]
    show k_m1_sum_fail,eax,1
    show k_m_status,[m_nv_status],8
    say k_nl
    ret


%macro BMB_RM_DATA 0
k_m1: db 'M1 RM objects over GSP RPC',10,0
k_m1_ok: db 'M1 ok: client, device, subdevice, VAS allocated; name and arch read back; client freed.',10,0
k_m1_fail: db 'M1 FAIL at step ',0
k_m1_sum_ok: db 'M1 PASS (RM objects, readback, free).',0
k_m1_sum_fail: db 'M1 FAIL step ',0
k_m_bad_static: db 'M1: static info failed its region checks.',10,0
k_m_bad_nvkv: db 'M1: GSP_INIT static info NVKV decode failed.',10,0
k_m_bad_di: db 'M1: device info numEntries over 32.',10,0
k_m_not_sent: db 'M1: RPC not sent (CMDQ full or doorbell refused).',10,0
k_m_timeout: db 'M1: no reply in 10 s, function ',0
k_m_status: db ' status ',0
k_m_alloc: db 'alloc class ',0
k_m_h: db ' handle ',0
k_m_ctl: db 'control ',0
k_m_fb: db 'FB length ',0
k_m_name: db 'name ',0
k_m_same: db ' (static info: same)',10,0
k_m_differs: db ' (static info: differs)',10,0
k_m_icli: db 'internal client ',0
k_m_idev: db ' device ',0
k_m_isub: db ' subdevice ',0
k_m_rgn: db 'FB region ',0
k_m_base: db ' base ',0
k_m_lim: db ' limit ',0
k_m_rsv: db ' reserved ',0
k_m_prot: db ' prot ',0
k_m_arch: db 'arch ',0
k_m_impl: db ' impl ',0
k_m_rev: db ' rev ',0
k_m_eng: db 'engine type ',0
k_m_rl: db ' runlist ',0
k_m_rl_gr: db ' runlist GR0 ',0
k_m_rl_ce: db ' COPY0 ',0
k_m_freed: db 'client freed.',10,0
%endmacro

%macro BMB_RM_BSS 0
alignb 16
m_tx: resb M_TX_BYTES
m_static: resb STATIC_BYTES
m_sum: resq 8
m_rl_gr: resd 1
m_rl_ce: resd 1
m_nv_status: resd 1
m_step: resb 1
m_fail_step: resb 1
m_ok: resb 1
m_client_up: resb 1
m_static_ok: resb 1
%endmacro
