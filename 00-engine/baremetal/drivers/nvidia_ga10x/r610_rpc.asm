%include "drivers/nvidia_ga10x/r610_structs.inc"
%ifndef BMB_STEP
%define BMB_STEP 9
%endif

; Clear fixed destination then consume packed host inputs in field order.
%macro clear_bytes 1
    push rdi
    xor eax,eax
    mov ecx,%1
    rep stosb
    pop rdi
%endmacro
; WPR input = 23 cold-boot qwords from radix root through VGA size + flags byte.
api wpr_meta
    clear_bytes WPR_BYTES
    mov rax,WPR_MAGIC
    stosq
    mov eax,1
    stosq
    mov ecx,23
    rep movsq
    mov al,[rsi]
    and al,1
    mov [rdi+R610_WPR.flags-R610_WPR.boot_count],al
    ret
; dst, NUL-terminated ASCII tag, DMA, bytes. Cold contiguous SYSMEM.
api libos_region
    mov r9,rcx
    clear_bytes LIBOS_BYTES
    xor eax,eax
    mov ecx,8
.tag:
    movzx r8d,byte [rsi]
    test r8b,r8b
    jz .end
    shl rax,8
    or rax,r8
    inc rsi
    loop .tag
.end:
    mov [rdi],rax
    mov [rdi+8],rdx
    mov [rdi+16],r9
    mov word [rdi+24],0x0101
    ret
; dst, queue DMA, eight optional qwords (four address/size pairs).
api cached_args
    mov r8,rsi
    clear_bytes ARGS_BYTES
    mov [rdi],r8
    mov dword [rdi+8],129
    mov dword [rdi+16],0x1000
    mov dword [rdi+24],0x41000
    mov dword [rdi+32],16
    mov dword [rdi+40],4096
    mov dword [rdi+48],65536
    mov dword [rdi+56],4
    mov dword [rdi+60],12
    lea rdi,[rdi+88]
    mov rsi,rdx
    mov ecx,8
    rep movsq
    ret
; dst, facts packed as 10 qwords, 5 dwords, bridge/FLR/primary/passthru bytes,
; u32 hypervisor type and u64 host page size. Unavailable fields are zero.
api system_info
    clear_bytes SYSTEM_BYTES
    mov r8,rdi
    mov ecx,100
    rep movsb
    mov ax,[rsi]
    mov [r8+124],ax
    mov al,[rsi+2]
    mov [r8+896],al
    mov al,[rsi+3]
    mov [r8+842],al
    mov eax,[rsi+4]
    mov [r8+836],eax
    mov rax,[rsi+8]
    mov [r8+920],rax
    ret
; dst, native channel fields packed without the four-byte array alignment pad.
api channel_params
    mov ecx,68
    rep movsb
    xor eax,eax
    stosd
    mov ecx,300
    rep movsb
    xor eax,eax
    stosd
    ret
; Output (client/device/outer PASID/root/entry count/VA space) from packed input.
api set_page_directory
    clear_bytes SET_PD_BYTES
    mov r8,rdi
    mov ecx,3
    rep movsd
    lodsq
    mov [r8+16],rax
    lodsd
    mov [r8+24],eax
    mov dword [r8+28],8
    lodsd
    mov [r8+32],eax
    mov dword [r8+40],1
    mov dword [r8+44],-1
    ret
; Envelope destination must hold fixed header and RDX parameter bytes.
; RSI = packed [client,parent,object,class,flags,inline...] or
; [client,object,cmd,rpcFlags,ctrlFlags,rights,inline...].
api rm_alloc
    mov r8,rdi
    mov ecx,4
    rep movsd
    xor eax,eax
    stosd
    mov eax,edx
    stosd
    movsd
    xor eax,eax
    stosd
    jmp rm_copy_params
api rm_control
    mov r8,rdi
    mov ecx,3
    rep movsd
    xor eax,eax
    stosd
    mov eax,edx
    stosd
    mov ecx,3
    rep movsd
    xor eax,eax
    stosq
rm_copy_params:
    mov ecx,edx
    rep movsb
    mov rax,rdi
    sub rax,r8
    ret
; dst, client, subdevice, boost flags (u8), duration (u32).
api perf_boost
    mov r10d,r8d
    mov r8d,ecx
    mov r9d,edx
    clear_bytes 48
    mov [rdi],esi
    mov [rdi+4],r9d
    mov dword [rdi+8],PERF_BOOST_2X
    mov dword [rdi+16],8
    mov [rdi+40],r8b
    mov [rdi+44],r10d
    ret
; (static-info, length, index): return pointer to checked FB region or NULL.
api static_region
    xor eax,eax
    cmp rsi,STATIC_BYTES
    jb .ret
    mov ecx,[rdi+STATIC_REGION_COUNT]
    cmp ecx,16
    ja .ret
    cmp edx,ecx
    jae .ret
    imul edx,STATIC_REGION_BYTES
    lea rdx,[rdi+rdx+STATIC_REGION_ARRAY]
    mov rcx,[rdx+8]
    sub rcx,[rdx]
    jc .ret
    inc rcx
    jz .ret
    cmp [rdx+16],rcx
    ja .ret
    mov rax,rdx
.ret:
    ret
; (rpc header, available bytes, output 80 bytes) returns bool.
api hs_binary_event
    xor eax,eax
    cmp rsi,112
    jb .ret
    cmp dword [rdi],RPC_VERSION
    jne .ret
    cmp dword [rdi+4],RPC_SIGNATURE
    jne .ret
    cmp dword [rdi+8],112
    jne .ret
    cmp dword [rdi+12],HS_BINARY
    jne .ret
    lea rsi,[rdi+32]
    mov rdi,rdx
    mov ecx,10
    rep movsq
    mov eax,1
.ret:
    ret

; wire(dst[65536], body, n, function, transportSeq, rpcSeq) -> padded bytes.
; 620: 24-byte msgq v2 element header + 32-byte RPC header, no checksum/seqNum;
; the transport sequence is unused and rpcSeq goes in the RPC header.
api rpc_wire
%if QV2
    cmp rdx,65480
    ja .bad
    mov r10,rdi
    mov dword [rdi+0],MCTP_MAGIC
    lea eax,[rdx+56]
    mov [rdi+4],eax                 ; mctpPayloadSize = 24 + 32 + n
    mov dword [rdi+8],MCTP_HEADER
    mov dword [rdi+12],NVDM_HEADER
    lea eax,[rdx+32]
    mov [rdi+16],eax                ; nvdmPayloadSize = 32 + n
    mov dword [rdi+20],0
    mov dword [rdi+24],RPC_VERSION
    mov dword [rdi+28],RPC_SIGNATURE
    mov [rdi+32],eax                ; RPC length = 32 + n
    mov [rdi+36],ecx                ; function
    mov qword [rdi+40],-1           ; rpc_result, rpc_result_private
    mov [rdi+48],r9d                ; sequence
    mov dword [rdi+52],0            ; u (gfid)
    add rdi,56
    mov rcx,rdx
    rep movsb
    lea r11,[rdx+63]
    and r11,-8
    lea rcx,[r10+r11]
    sub rcx,rdi
    xor eax,eax
    rep stosb
    mov rax,r11
    ret
.bad:
    xor eax,eax
    ret
%else
    cmp rdx,65488
    ja .bad
    mov r10,rdi
    mov dword [rdi],MCTP_HEADER
    mov dword [rdi+R610_MCTP.nvdm],NVDM_HEADER
    mov dword [rdi+R610_MCTP.checksum],0
    mov [rdi+R610_MCTP.seq],r8d
    mov dword [rdi+R610_MCTP_size+R610_RPC.version],RPC_VERSION
    mov dword [rdi+R610_MCTP_size+R610_RPC.signature],RPC_SIGNATURE
    lea rax,[rdx+32]
    mov [rdi+R610_MCTP_size+R610_RPC.length],eax
    mov [rdi+R610_MCTP_size+R610_RPC.function],ecx
    mov qword [rdi+R610_MCTP_size+R610_RPC.result],-1
    mov [rdi+R610_MCTP_size+R610_RPC.seq],r9d
    mov dword [rdi+R610_MCTP_size+R610_RPC.gfid],0
    add rdi,48
    mov rcx,rdx
    rep movsb
    lea r11,[rdx+55]
    and r11,-8
    lea rcx,[r10+r11]
    sub rcx,rdi
    xor eax,eax
    rep stosb
    mov rsi,r10
    mov rcx,r11
    call xor_fold
    mov [r10+8],eax
    mov rax,r11
    ret
.bad:
    xor eax,eax
    ret
%endif
xor_fold:
    xor eax,eax
    shr ecx,3
.word:
    xor rax,[rsi]
    add rsi,8
    dec ecx
    jnz .word
    mov rdx,rax
    shr rdx,32
    xor eax,edx
    ret
; validate(dst, available, expected transport seq, function, rpc seq) -> bool.
api rpc_validate
%if QV2
    cmp rsi,56
    jb .bad
    cmp dword [rdi+0],MCTP_MAGIC
    jne .bad
    cmp dword [rdi+8],MCTP_HEADER
    jne .bad
    cmp dword [rdi+12],NVDM_HEADER
    jne .bad
    mov eax,[rdi+4]                 ; mctpPayloadSize
    sub eax,24
    cmp eax,32
    jb .bad
    cmp eax,65512                   ; max RPC length: 32 + 65480 body bytes
    ja .bad
    cmp eax,[rdi+16]                ; nvdmPayloadSize == mctpPayloadSize - 24
    jne .bad
    cmp dword [rdi+24],RPC_VERSION
    jne .bad
    cmp dword [rdi+28],RPC_SIGNATURE
    jne .bad
    cmp [rdi+32],eax                ; RPC length == nvdmPayloadSize
    jne .bad
    cmp [rdi+36],ecx                ; function
    jne .bad
    cmp [rdi+48],r8d                ; sequence
    jne .bad
    add eax,24+7                    ; padded wire = align8(24-byte element + RPC length)
    and eax,-8
    cmp rsi,rax
    jb .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
%else
    cmp rsi,48
    jb .bad
    cmp [rdi+R610_MCTP.seq],edx
    jne .bad
    cmp [rdi+R610_MCTP_size+R610_RPC.function],ecx
    jne .bad
    cmp [rdi+R610_MCTP_size+R610_RPC.seq],r8d
    jne .bad
    cmp dword [rdi],MCTP_HEADER
    jne .bad
    cmp dword [rdi+R610_MCTP.nvdm],NVDM_HEADER
    jne .bad
    cmp dword [rdi+R610_MCTP_size+R610_RPC.version],RPC_VERSION
    jne .bad
    cmp dword [rdi+R610_MCTP_size+R610_RPC.signature],RPC_SIGNATURE
    jne .bad
    mov ecx,[rdi+R610_MCTP_size+R610_RPC.length]
    sub ecx,32
    cmp ecx,65488
    ja .bad
    add ecx,55
    and ecx,-8
    cmp rsi,rcx
    jb .bad
    mov rsi,rdi
    call xor_fold
    test eax,eax
    setz al
    movzx eax,al
    ret
.bad:
    xor eax,eax
    ret
%endif

api queue_init
%if QV2
    clear_bytes 4096
    mov word [rdi+0],2              ; msgq versionMajor
    mov word [rdi+2],0              ; versionMinor
    mov dword [rdi+4],0x40000       ; CMDQ size
    mov dword [rdi+8],4096          ; msgSize
    mov dword [rdi+12],63           ; msgCount
    mov dword [rdi+16],4096         ; entryOff
    ret
%else
    clear_bytes 4096
    mov dword [rdi+4],0x40000
    mov dword [rdi+8],4096
    mov dword [rdi+12],63
    mov dword [rdi+20],1
    mov dword [rdi+24],32
    mov dword [rdi+28],4096
    ret
%endif
; 620 STATQ header (written by the simulated GSP; hardware GSP writes its own).
api queue_init_stat
%if QV2
    clear_bytes 4096
    mov word [rdi+0],2
    mov word [rdi+2],0
    mov dword [rdi+4],0x80000       ; STATQ size (512 KiB)
    mov dword [rdi+8],4096
    mov dword [rdi+12],127
    mov dword [rdi+16],4096
    ret
%else
    jmp queue_init
%endif

%if QV2
; queue_hdr_valid(rdi = header, esi = expected size, edx = expected count) -> eax
queue_hdr_valid:
    xor eax,eax
    cmp word [rdi+0],2
    jne .out
    cmp word [rdi+2],0
    jne .out
    cmp dword [rdi+4],esi
    jne .out
    cmp dword [rdi+8],4096
    jne .out
    cmp dword [rdi+12],edx
    jne .out
    cmp dword [rdi+16],4096
    jne .out
    mov eax,1
.out:
    ret
%endif

; Producer, peer, padded wire, size. Return slots or zero if full/malformed.
api queue_push
%if QV2
%if BMB_STEP >= 6
    ; 620 CMDQ push: copy the wire into 4 KiB ring slots, advance the software
    ; write counter and publish it in NV_PGSP_QUEUE_HEAD0 (also the doorbell).
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdi                     ; CMDQ header
    mov r12,rdx                     ; wire
    mov r13,rcx                     ; wire bytes
    cmp r13,24
    jb .bad
    cmp r13,65536
    ja .bad
    mov rdi,r15
    mov esi,0x40000
    mov edx,63
    call queue_hdr_valid
    test eax,eax
    jz .bad
    ; slots = ceil(bytes / 4096)
    lea r14,[r13+4095]
    shr r14,12                      ; r14d = slots
    ; free = 63 - (q_tx_write - tail); tail from NV_PGSP_QUEUE_TAIL0
    mov edi,NV_GSP_QUEUE_TAIL0
    call gpu_rd32
    mov ebx,[q_tx_write]
    mov ecx,ebx
    sub ecx,eax                     ; used (unsigned; huge on reset)
    cmp ecx,63
    jbe .used_ok
    xor ecx,ecx
.used_ok:
    mov eax,63
    sub eax,ecx                     ; free
    cmp r14d,eax
    ja .bad
    ; copy slots starting at (q_tx_write % 63)
    mov eax,ebx
    xor edx,edx
    mov ecx,63
    div ecx
    mov ebp,edx                     ; slot index
    mov r11d,r14d                   ; loop count (no calls inside)
.slot:
    mov eax,ebp
    shl rax,12
    lea rdi,[r15+rax+0x1000]
    push rdi
    xor eax,eax
    mov ecx,512
    rep stosq
    pop rdi
    mov rax,4096
    cmp rax,r13
    cmova rax,r13                   ; bytes copied into this slot (rep clobbers rcx)
    mov rsi,r12
    mov rcx,rax
    rep movsb
    add r12,rax
    sub r13,rax
    inc ebp
    cmp ebp,63
    jb .no_wrap
    xor ebp,ebp
.no_wrap:
    dec r11d
    jnz .slot
    mfence
    add ebx,r14d                    ; new q_tx_write
    mov edi,NV_GSP_QUEUE_HEAD0
    mov esi,ebx
    call gpu_wr32
    test eax,eax
    jz .bad
    mov [q_tx_write],ebx
    mov eax,r14d
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
%else
    xor eax,eax                         ; S2-S4 images carry no MMIO queue writes
    ret
%endif
%else
    mov r9d,1
    jmp queue_transfer
%endif
; Producer, peer, output, capacity. Returns bytes transferred or zero.
api queue_pop
%if QV2
%if BMB_STEP >= 6
    ; 620 STATQ pop: head from NV_PGSP_MSGQ_HEAD0, copy the message slots to
    ; out, advance q_rx_read and publish it in NV_PGSP_MSGQ_TAIL0.
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdi                     ; STATQ header
    mov r13,rdx                     ; out
    mov r14,rcx                     ; capacity bytes
    mov rdi,r15
    mov esi,0x80000
    mov edx,127
    call queue_hdr_valid
    test eax,eax
    jz .bad
    mov edi,NV_GSP_MSGQ_HEAD0
    call gpu_rd32
    mov r12d,eax                    ; GSP write pointer
    mov ebx,[q_rx_read]
    mov ebp,r12d
    sub ebp,ebx                     ; avail
    cmp ebp,127
    jbe .avail_ok
    xor ebp,ebp
.avail_ok:
    test ebp,ebp
    jz .bad
    ; first slot = q_rx_read % 127
    mov eax,ebx
    xor edx,edx
    mov ecx,127
    div ecx
    mov r11d,edx                    ; slot index
    mov eax,r11d
    shl rax,12
    lea rsi,[r15+rax+0x1000]
    cmp dword [rsi+0],MCTP_MAGIC
    jne .bad
    cmp dword [rsi+8],MCTP_HEADER
    jne .bad
    mov eax,[rsi+4]                 ; mctpPayloadSize
    cmp eax,24
    jb .bad
    cmp eax,65536
    ja .bad
    lea r12d,[rax+4095]
    shr r12d,12                     ; nElems
    cmp r12d,ebp
    ja .bad
    mov eax,r14d
    shr eax,12
    cmp r12d,eax
    ja .bad
    ; copy nElems 4 KiB slots to out
    mov r10d,r12d
.copy:
    mov eax,r11d
    shl rax,12
    lea rsi,[r15+rax+0x1000]
    mov rdi,r13
    mov ecx,512
    rep movsq
    add r13,4096
    inc r11d
    cmp r11d,127
    jb .copy_next
    xor r11d,r11d
.copy_next:
    dec r10d
    jnz .copy
    mfence
    add ebx,r12d                    ; new q_rx_read
    mov edi,NV_GSP_MSGQ_TAIL0
    mov esi,ebx
    call gpu_wr32
    test eax,eax
    jz .bad
    mov [q_rx_read],ebx
    mov eax,r12d
    jmp .out
.bad:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
%else
    xor eax,eax                         ; S2-S4 images carry no MMIO queue reads
    ret
%endif
%else
    xor r9d,r9d
%endif
queue_transfer:
    push rdi
    call queue_header_valid
    test eax,eax
    jz .unlink
    test rsi,rsi
    jnz .peer
    test r9d,r9d
    jz .unlink
    ; Before status linking the local RX header is still reset.
    mov rsi,rdi
.peer:
    mov rdi,rsi
    call queue_header_valid
    test eax,eax
    jz .unlink
    mov eax,[rsi+24]
    add rsi,rax                 ; peer's swapped RX header
    pop rdi
    mov r10d,[rdi+16]
    mov r11d,[rsi]
    cmp r10d,63
    jae .bad
    cmp r11d,63
    jae .bad
    test r9d,r9d
    jnz .push
    cmp r10d,r11d
    je .bad
    lfence
    mov eax,r11d
    inc eax
    shl eax,12
    mov eax,[rdi+rax+24]
    sub eax,32
    cmp eax,65488
    ja .bad
    add eax,55
    and eax,-8
    cmp rcx,rax
    jb .bad
    mov ecx,eax
    jmp .size
.push:
    cmp rcx,48
    jb .bad
    cmp rcx,65536
    ja .bad
    mov eax,[rdx+24]
    sub eax,32
    cmp eax,65488
    ja .bad
    add eax,55
    and eax,-8
    cmp rax,rcx
    jne .bad
.size:
    lea eax,[rcx+4095]
    shr eax,12
    push rbx
    push rbp
    push r12
    push r13
    mov r13,rdi
    mov r12,rsi
    mov ebp,eax
    mov ebx,r10d
    sub ebx,r11d
    jns .used
    add ebx,63
.used:
    test r9d,r9d
    jz .read_index
    neg ebx
    add ebx,62
    jmp .check
.read_index:
    mov r10d,r11d
.check:
    cmp ebp,ebx
    ja .no_space
    mov r11,rcx
    mov r8,rcx
.chunk:
    lea eax,[r10+1]
    shl eax,12
    lea rdi,[r13+rax]
    mov rsi,rdx
    test r9d,r9d
    jnz .copy
    xchg rdi,rsi
.copy:
    mov ecx,4096
    cmp rcx,r8
    cmova rcx,r8
    sub r8,rcx
    add rdx,rcx
    rep movsb
    inc r10d
    cmp r10d,63
    jb .next
    xor r10d,r10d
.next:
    test r8,r8
    jnz .chunk
    mfence
    mov eax,ebp
    test r9d,r9d
    jz .publish_read
    mov [r13+16],r10d
    jmp .out
.publish_read:
    mov [r12],r10d
    mov rax,r11
    jmp .out
.no_space:
    xor eax,eax
.out:
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
.unlink:
    pop rdi
.bad:
    xor eax,eax
    ret

; The two peers must agree on swapped RX headers before status consumption.
api queue_header_valid
    xor eax,eax
    cmp dword [rdi],0
    jne .out
    cmp dword [rdi+R610_TX.size],0x40000
    jne .out
    cmp dword [rdi+R610_TX.msg_size],4096
    jne .out
    cmp dword [rdi+R610_TX.count],63
    jne .out
    cmp dword [rdi+R610_TX.write],63
    jae .out
    test byte [rdi+R610_TX.flags],1
    jz .out
    cmp dword [rdi+R610_TX.entries],4096
    jne .out
    mov eax,[rdi+R610_TX.rx_offset]
    test al,3
    jnz .invalid
    sub eax,32
    cmp eax,4096-4-32
    setbe al
    movzx eax,al
.out:
    ret
.invalid:
    xor eax,eax
    ret
; queue_publish: 620 B8 publishes the prebuilt CMDQ slot 0 by writing the
; current software write pointer to NV_PGSP_QUEUE_HEAD0. eax = 1 written.
api queue_publish
%if QV2
%if BMB_STEP >= 6
    mov esi,[q_tx_write]
    mov edi,NV_GSP_QUEUE_HEAD0
    jmp gpu_wr32
%else
    xor eax,eax
    ret
%endif
%else
    mov eax,1
    ret
%endif

; Caller-owned stream cursor = source, remaining (u64), function, transport
; sequence, RPC sequence, emitted-count (u32). Emits one retryable record.
api rpc_fragment
    cmp qword [rsi+8],0
    je .done
    push rbx
    push r12
    mov rbx,rsi
    mov rsi,[rbx]
%if QV2
    mov r12d,65480
%else
    mov r12d,65488
%endif
    cmp [rbx+8],r12
    cmovb r12,[rbx+8]
    mov rdx,r12
    mov ecx,[rbx+16]
    cmp dword [rbx+28],0
    je .first
    mov ecx,RPC_CONTINUATION
.first:
    mov r8d,[rbx+20]
    mov r9d,[rbx+24]
    call rpc_wire
    add [rbx],r12
    sub [rbx+8],r12
    inc dword [rbx+20]
    inc dword [rbx+24]
    inc dword [rbx+28]
    pop r12
    pop rbx
    ret
.done:
    xor eax,eax
    ret

; Extract FB length, BAR PDEs, internal handles and FW reservation offsets.
; Caller gets eight qwords, or a zero return for an invalid region collection.
api static_summary
    cmp rsi,STATIC_BYTES
    jb .bad
    cmp dword [rdi+STATIC_REGION_COUNT],16
    ja .bad
    push rbx
    push r12
    mov r12,rdx
    xor ebx,ebx
.check:
    cmp ebx,[rdi+STATIC_REGION_COUNT]
    je .copy
    mov edx,ebx
    call static_region
    test rax,rax
    jz .invalid
    inc ebx
    jmp .check
.copy:
    mov rax,[rdi+STATIC_FB_LENGTH]
    mov [r12],rax
    mov rax,[rdi+STATIC_BAR1_PDE]
    mov [r12+8],rax
    mov rax,[rdi+STATIC_BAR2_PDE]
    mov [r12+16],rax
    mov eax,[rdi+STATIC_CLIENT]
    mov [r12+24],rax
    mov eax,[rdi+STATIC_DEVICE]
    mov [r12+32],rax
    mov eax,[rdi+STATIC_SUBDEVICE]
    mov [r12+40],rax
    mov rax,[rdi+STATIC_WPR_LAYOUT]
    mov [r12+48],rax
    mov rax,[rdi+STATIC_WPR_LAYOUT+8]
    mov [r12+56],rax
    mov eax,1
    jmp .out
.invalid:
    xor eax,eax
.out:
    pop r12
    pop rbx
    ret
.bad:
    xor eax,eax
    ret

; Validate reply identity, transport integrity and both RPC and RM status fields.
; Args match rpc_validate. Inline RM status applies specifically to 76 or 103.
%if QV2
%define RPC_REPLY_RESULT 40             ; rpc_result + rpc_result_private
%define RPC_REPLY_LENGTH 32             ; RPC length
%define RPC_REPLY_BODY 56               ; 24-byte element header + 32-byte RPC header
%else
%define RPC_REPLY_RESULT 32
%define RPC_REPLY_LENGTH 24
%define RPC_REPLY_BODY 48
%endif
api rpc_reply_ok
    push rdi
    push rcx
    call rpc_validate
    pop rcx
    pop rdi
    test eax,eax
    jz .out
    cmp qword [rdi+RPC_REPLY_RESULT],0
    jne .bad
    cmp ecx,RPC_ALLOC
    je .alloc
    cmp ecx,RPC_CONTROL
    jne .out
    cmp dword [rdi+RPC_REPLY_LENGTH],32+40
    jb .bad
    cmp dword [rdi+RPC_REPLY_BODY+12],0
    jne .bad
    ret
.alloc:
    cmp dword [rdi+RPC_REPLY_LENGTH],32+32
    jb .bad
    cmp dword [rdi+RPC_REPLY_BODY+16],0
    jne .bad
.out:
    ret
.bad:
    xor eax,eax
    ret
