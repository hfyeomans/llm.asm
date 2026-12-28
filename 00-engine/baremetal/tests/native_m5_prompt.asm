; tests/native_m5_prompt.asm -- host test of the M5 (Qwen3.5) prompt builder
; and tokenizer on a GGUF tokenizer (real or synthetic fixture).
;
; Assembles the REAL m5/m5_prompt.inc + kernels/sm86/qwen35-moe/host_tokenizer.asm
; + gguf_qwen35.asm, links shared tokenizer/pretok/syscalls objects, and reads a
; binary message list from stdin:
;   u32 count, then count * { u32 role, u32 len, len bytes text }
; Calls m5_build_prompt(msgs, count, text_ids) and writes to stdout:
;   u32 n_tokens, n_tokens * u32 token ids.
; argv[1] = GGUF path. Exit 0 on success.
bits 64
default rel
extern sys_openat_ro,sys_close,sys_fstat,sys_mmap_file,sys_write_all
%define M5_TEXT_CAP 262144
%define HTTP_MSG_ENTRY_SZ 24
%include "gguf_qwen35.asm"
%include "host_tokenizer.asm"
%include "m5_prompt.inc"

section .bss
vocab: resq 1
inbuf: resb 65536
msgs: resb 64 * HTTP_MSG_ENTRY_SZ
count: resd 1

section .text
global _start
_start:
    mov rdi,[rsp+16]                    ; argv[1] = GGUF path
    test rdi,rdi
    jz .bad
    call gg_open
    call tokenizer_init
    mov r15,[rsp+24]                    ; optional argv[2]: "raw" tokenizes text
    ; read all of stdin into inbuf
    xor r12d,r12d
.read:
    mov eax,0                           ; sys_read
    xor edi,edi
    lea rsi,[inbuf+r12]
    mov edx,65536
    sub edx,r12d
    jz .bad
    syscall
    test rax,rax
    js .bad
    jz .read_done
    add r12,rax
    jmp .read
.read_done:
    test r15,r15
    jz .parse_start
    cmp byte [r15],'r'
    jne .parse_start
    ; raw mode: tokenize the whole stdin text as an explicitly formatted ChatML
    ; prompt, like the reference template renderer.
    lea rdi,[rel text_ids]
    lea rsi,[rel inbuf]
    mov rdx,r12
    call encode_raw
    lea rcx,[rel text_ids]
    sub rdi,rcx
    shr rdi,2
    mov [rel count],edi
    jmp .write_out
.parse_start:
    ; parse: u32 count
    lea rbx,[inbuf]
    lea r13,[inbuf+r12]                 ; end
    lea rax,[rbx+4]
    cmp rax,r13
    ja .bad
    mov eax,[rbx]
    mov [rel msg_count],eax
    add rbx,4
    cmp eax,64
    ja .bad
    xor r14d,r14d                       ; index
.parse_lp:
    cmp r14d,[rel msg_count]
    jae .parse_done
    lea rax,[rbx+8]
    cmp rax,r13
    ja .bad
    mov r15d,[rbx]                      ; role
    mov edx,[rbx+4]                     ; len
    add rbx,8
    lea rax,[rbx+rdx]
    cmp rax,r13
    ja .bad
    ; msgs[i] = { dq role; dq text_ptr; dq text_len }
    imul rax,r14,HTTP_MSG_ENTRY_SZ
    lea rcx,[rel msgs]
    add rcx,rax
    mov eax,r15d
    mov [rcx],rax
    mov [rcx+8],rbx
    mov eax,edx
    mov [rcx+16],rax
    add rbx,rdx
    inc r14d
    jmp .parse_lp
.parse_done:
    lea rdi,[rel msgs]
    mov esi,[rel msg_count]
    lea rdx,[rel text_ids]
    call m5_build_prompt
    lea rcx,[rel text_ids]
    sub rax,rcx
    shr rax,2
    mov [rel count],eax
.write_out:
    mov edi,1
    lea rsi,[rel count]
    mov edx,4
    call sys_write_all
    mov edi,1
    lea rsi,[rel text_ids]
    mov edx,[rel count]
    shl rdx,2
    call sys_write_all
    xor edi,edi
    jmp .exit
.bad:
    mov edi,1
.exit:
    mov eax,231
    syscall
fatal:
    mov edi,1
    mov eax,231
    syscall

section .bss
msg_count: resd 1
