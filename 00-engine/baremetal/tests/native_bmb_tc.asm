; tests/native_bmb_tc.asm -- host test of the BMB engine HTTP path.
;
; Assembles the REAL net/http_openai.inc with -DBMB_ENGINE (the same flag as
; the bmb engine images) and drives http_try_handle() from stdin, like
; tests/native_http_sec.asm. TCP writes go to stdout. argv[1] picks the
; fixture engine reply:
;   tool    "Hello <tool_call>{"name":"read_code","arguments":{}}</tool_call>"
;   badcall "Hi <tool_call>{}</tool_call> and more"
;   big     a 16000-byte prefix + a tool call whose escaped full reply does
;           not fit the response buffer, while prefix + call does
;   fail    returns -1 (prompt rejected, like the M3 context limit)
; Exit status 0 when the response was produced and the RX guard byte is intact.
bits 64
default rel
global _start
%define BMB_ENGINE
%define TH_YOU_FG 0
%define BIG_PREFIX  16000
%define BIG_SLASHES 16000
%macro say 1
%endmacro
%include "net/tcp_layout.inc"

section .text
%define HTTP_HAS_FB 1
%include "net/http_openai.inc"

_start:
    lea rdi,[fixture_generate_tool]
    cmp qword [rsp],1
    je .reg
    mov rsi,[rsp+16]
%ifdef BM_M5
    cmp byte [rsi],'m'
    jne .not_m5
    cmp byte [rsi+1],'5'
    jne .badcall
    cmp byte [rsi+2],'t'
    jne .m5_not_t
    cmp byte [rsi+3],'a'                ; "m5tail" vs "m5tool"
    je .m5_tail
    lea rdi,[fixture_generate_m5tool]
    jmp .reg
.m5_not_t:
    cmp byte [rsi+2],'w'
    je .m5_ws
    cmp byte [rsi+2],'p'
    je .m5_params
    cmp byte [rsi+2],'j'
    je .m5_json
    cmp byte [rsi+2],'e'
    je .m5_empty
    cmp byte [rsi+2],'u'
    je .m5_unclosed
    cmp byte [rsi+2],'s'
    je .m5_suffix
    jmp .badcall
.m5_suffix:
    lea rdi,[fixture_generate_m5suffix]
    jmp .reg
.m5_ws:
    lea rdi,[fixture_generate_m5ws]
    jmp .reg
.m5_params:
    lea rdi,[fixture_generate_m5params]
    jmp .reg
.m5_json:
    lea rdi,[fixture_generate_m5json]
    jmp .reg
.m5_empty:
    lea rdi,[fixture_generate_m5empty]
    jmp .reg
.m5_unclosed:
    lea rdi,[fixture_generate_m5unclosed]
    jmp .reg
.m5_tail:
    lea rdi,[fixture_generate_m5tail]
    jmp .reg
.not_m5:
    cmp byte [rsi],'d'
    jne .not_dump
    cmp byte [rsi+1],'u'
    jne .not_dump
    cmp byte [rsi+2],'m'
    jne .not_dump
    cmp byte [rsi+3],'p'
    jne .not_dump
    lea rdi,[fixture_generate_dump]
    jmp .reg
.not_dump:
%endif
    cmp byte [rsi],'b'
    jne .not_b
    cmp byte [rsi+1],'i'                ; "big" vs "badcall"
    jne .badcall
    jmp .big
.not_b:
    cmp byte [rsi],'f'
    jne .not_f
    cmp byte [rsi+2],'i'                ; "fail" (-1) vs "fault" (-2)
    je .fail
    lea rdi,[fixture_generate_fault]
    jmp .reg
.not_f:
    cmp byte [rsi],'t'
    je .reg
    cmp byte [rsi],'o'
    jne .badcall
    lea rdi,[fixture_generate_over]
    jmp .reg
.badcall:
    lea rdi,[fixture_generate_badcall]
    jmp .reg
.big:
    lea rdi,[fixture_generate_big]
    jmp .reg
.fail:
    lea rdi,[fixture_generate_fail]
.reg:
    call http_register_engine
    lea rsi,[fixture_token]
    lea rdi,[http_token]
    mov ecx,32
    rep movsb
    lea rbx,[net_tcp_conns]
    mov byte [rbx+TCB_STATE],TCP_ESTABLISHED
    lea r12,[rx]
    mov [rbx+TCB_RX_PTR],r12
    xor ebp,ebp
.read:
    xor eax,eax
    xor edi,edi
    lea rsi,[r12+rbp]
    mov edx,TCP_RX_BUF_CAP
    sub edx,ebp
    syscall
    test eax,eax
    js fail
    jz .dispatch
    add ebp,eax
    jmp .read
.dispatch:
    mov [rbx+TCB_RX_LEN],ebp
    mov rdi,rbx
    call http_try_handle
    xor edi,edi
    cmp byte [rx+TCP_RX_BUF_CAP],0xa5
    je exit_process
fail:
    mov edi,1
exit_process:
    mov eax,60
    syscall

; ---------------------------------------------------------------------------
; fixture_emit(rdi = bytes, rsi = length, rdx = req, rcx = stats)
; Feeds the bytes through the request's stream callback in 1024-byte pieces.
; ---------------------------------------------------------------------------
fixture_emit:
    push rbx
    push r12
    push r13
    push r14
    mov rbx,rdi
    mov r12,rsi
    mov r13,rdx
    mov r14,rcx
.lp:
    test r12,r12
    jz .done
    mov esi,1024
    cmp r12,rsi
    cmovb rsi,r12
    mov rdi,rbx
    mov rdx,[r13+HREQ_CB_CTX]
    push rsi
    call [r13+HREQ_STREAM_CB]
    pop rsi
    test eax,eax
    jz .done
    add rbx,rsi
    sub r12,rsi
    jmp .lp
.done:
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

%macro FIXTURE_STATS 0
    mov qword [r13+HSTAT_PROMPT_TOKS],3
    mov qword [r13+HSTAT_COMP_TOKS],1
    mov qword [r13+HSTAT_TPS10],100
    mov qword [r13+HSTAT_FINISH],0
%endmacro

fixture_generate_tool:
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    FIXTURE_STATS
    lea rdi,[fixture_reply_tool]
    mov rsi,fixture_reply_tool_len
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    xor eax,eax
    pop r13
    pop r12
    ret

fixture_generate_badcall:
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    FIXTURE_STATS
    lea rdi,[fixture_reply_badcall]
    mov rsi,fixture_reply_badcall_len
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    xor eax,eax
    pop r13
    pop r12
    ret

%ifdef BM_M5
; One-line fixture generator: emit reply %1 with normal stats.
%macro M5_FIXTURE 1
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    FIXTURE_STATS
    lea rdi,[%1]
    mov rsi,%1_len
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    xor eax,eax
    pop r13
    pop r12
    ret
%endmacro

fixture_generate_m5tool:
    M5_FIXTURE fixture_reply_m5tool
fixture_generate_m5ws:
    M5_FIXTURE fixture_reply_m5ws
fixture_generate_m5params:
    M5_FIXTURE fixture_reply_m5params
fixture_generate_m5json:
    M5_FIXTURE fixture_reply_m5json
fixture_generate_m5empty:
    M5_FIXTURE fixture_reply_m5empty
fixture_generate_m5unclosed:
    M5_FIXTURE fixture_reply_m5unclosed
fixture_generate_m5tail:
    M5_FIXTURE fixture_reply_m5tail
fixture_generate_m5suffix:
    M5_FIXTURE fixture_reply_m5suffix

; dump: write the parsed/rendered http_msgs to stderr as
;   u32 count; count * { u32 role, u32 len, len bytes }
; then emit a normal M5 XML tool-call reply so the HTTP path completes.
fixture_generate_dump:
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    call fixture_dump_msgs
    FIXTURE_STATS
    lea rdi,[fixture_reply_m5tool]
    mov rsi,fixture_reply_m5tool_len
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    xor eax,eax
    pop r13
    pop r12
    ret

; fixture_dump_msgs(rdi = req)
fixture_dump_msgs:
    push rbx
    push rbp
    push r12
    push r13
    mov r12,[rdi+HREQ_MSGS_PTR]
    mov r13,[rdi+HREQ_MSG_COUNT]
    mov eax,r13d
    mov [rel dump_hdr],eax
    lea rsi,[rel dump_hdr]
    mov edx,4
    call dump_write
    xor ebx,ebx
.lp:
    cmp rbx,r13
    jae .done
    imul rax,rbx,HTTP_MSG_ENTRY_SZ
    lea rbp,[r12+rax]
    mov eax,[rbp]
    mov [rel dump_hdr],eax
    mov eax,[rbp+16]
    mov [rel dump_hdr+4],eax
    lea rsi,[rel dump_hdr]
    mov edx,8
    call dump_write
    mov edx,[rbp+16]
    test edx,edx
    jz .next
    mov rsi,[rbp+8]
    call dump_write
.next:
    inc rbx
    jmp .lp
.done:
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; dump_write(rsi = bytes, edx = len) -> all bytes to fd 2
dump_write:
    push rbx
    mov ebx,edx
    mov r8,rsi
.lp:
    test ebx,ebx
    jz .done
    mov eax,1
    mov edi,2
    mov rsi,r8
    mov edx,ebx
    syscall
    test eax,eax
    jle .done
    add r8,rax
    sub ebx,eax
    jmp .lp
.done:
    pop rbx
    ret
%endif

; fail: no output, returns -1 (the M3 engine's prompt-rejected result).
fixture_generate_fail:
    mov qword [rsi+HSTAT_PROMPT_TOKS],0
    mov qword [rsi+HSTAT_COMP_TOKS],0
    mov qword [rsi+HSTAT_TPS10],0
    mov qword [rsi+HSTAT_FINISH],0
    mov rax,-1
    ret

; fault: no output, returns -2 (the M3 wrapper's GPU-fault/dead result).
fixture_generate_fault:
    mov qword [rsi+HSTAT_PROMPT_TOKS],0
    mov qword [rsi+HSTAT_COMP_TOKS],0
    mov qword [rsi+HSTAT_TPS10],0
    mov qword [rsi+HSTAT_FINISH],2
    mov rax,-2
    ret

; over: complete tool call first, then 33 KiB of 'a' that overflows the
; non-stream collector (http_gen_trunc = 1).
fixture_generate_over:
    push rbx
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    FIXTURE_STATS
    lea rdi,[fixture_reply_tool]
    mov rsi,fixture_reply_tool_len
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    mov ebx,33
.ov:
    lea rdi,[k_aaa]
    mov esi,1024
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    dec ebx
    jnz .ov
    xor eax,eax
    pop r13
    pop r12
    pop rbx
    ret

; big: builds the reply in big_buf and streams it.
fixture_generate_big:
    push rbx
    push r12
    push r13
    mov r12,rdi
    mov r13,rsi
    FIXTURE_STATS
    lea rdi,[big_buf]
    mov ecx,BIG_PREFIX
    mov al,'a'
    rep stosb
    lea rsi,[k_big_pre]
    mov ecx,k_big_pre_len
    rep movsb
    mov ecx,BIG_SLASHES
    mov al,0x5c
    rep stosb
    lea rsi,[k_big_post]
    mov ecx,k_big_post_len
    rep movsb
    lea rbx,[big_buf]
    mov rsi,rdi
    sub rsi,rbx
    mov rdi,rbx
    mov rdx,r12
    mov rcx,r13
    call fixture_emit
    xor eax,eax
    pop r13
    pop r12
    pop rbx
    ret

tcp_send:
    mov eax,1
    mov edi,1
    syscall
    cmp rax,rdx
    jne fail
    mov eax,1
    ret

net_fmt_ip:
    mov rax,'10.0.0.1'
    mov [rdi],rax
    lea rax,[rdi+8]
    mov byte [rax],0
    ret

app_fs_find_web:
    lea rax,[fixture_app]
    mov edx,2
    ret

net_poll_rx_only:
tcp_flush_and_close:
nl:
ui_set_fg:
puts:
print_dec:
emit:
    ret

section .rodata
%include "net/net_data.inc"
%include "net/web_ui.inc"
fixture_token: db '0123456789abcdef0123456789abcdef'
fixture_app: db 'ok'

fixture_reply_tool:
    db 'Hello <tool_call>{"name":"read_code","arguments":{}}</tool_call>'
fixture_reply_tool_len equ ($ - fixture_reply_tool)

fixture_reply_badcall:
    db 'Hi <tool_call>{}</tool_call> and more'
fixture_reply_badcall_len equ ($ - fixture_reply_badcall)

%ifdef BM_M5
fixture_reply_m5tool:
    db 'Hello <tool_call>',10
    db '<function=read_code>',10
    db '</function>',10
    db '</tool_call>'
fixture_reply_m5tool_len equ ($ - fixture_reply_m5tool)

fixture_reply_m5ws:
    db 'Hi <tool_call>  ',10,9
    db '<function=read_code> ',10
    db ' </function>',10,32
    db ' </tool_call>',10,32,32
fixture_reply_m5ws_len equ ($ - fixture_reply_m5ws)

fixture_reply_m5params:
    db '<tool_call>',10
    db '<function=read_code>',10
    db '<parameter=code>',10,'1',10,'</parameter>',10
    db '</function>',10
    db '</tool_call>'
fixture_reply_m5params_len equ ($ - fixture_reply_m5params)

fixture_reply_m5json:
    db 'Hi <tool_call>',10
    db '{"name":"read_code","arguments":{}}',10
    db '</tool_call>'
fixture_reply_m5json_len equ ($ - fixture_reply_m5json)

fixture_reply_m5empty:
    db '<tool_call>',10,'</tool_call>'
fixture_reply_m5empty_len equ ($ - fixture_reply_m5empty)

fixture_reply_m5unclosed:
    db '<tool_call>',10
    db '<function=read_code>',10
    db '</tool_call>'
fixture_reply_m5unclosed_len equ ($ - fixture_reply_m5unclosed)

fixture_reply_m5tail:
    db '<tool_call>',10
    db '<function=read_code>',10
    db '</function>',10
    db 'JUNK',10
    db '</tool_call>'
fixture_reply_m5tail_len equ ($ - fixture_reply_m5tail)

fixture_reply_m5suffix:
    db 'Hello <tool_call>',10
    db '<function=read_code>',10
    db '</function>',10
    db '</tool_call>JUNK'
fixture_reply_m5suffix_len equ ($ - fixture_reply_m5suffix)
%endif

k_big_pre:  db '<tool_call>{"name":"read_code","arguments":{"x":"'
k_big_pre_len equ ($ - k_big_pre)
k_big_post: db '"}}</tool_call>'
k_big_post_len equ ($ - k_big_post)
k_aaa:      times 1024 db 'a'

section .data
rx: times TCP_RX_BUF_CAP db 0
    db 0xa5

section .bss
dump_hdr: resd 2
big_buf: resb BIG_PREFIX + k_big_pre_len + BIG_SLASHES + k_big_post_len
%imacro reserve_align 1
    resb (-($-$$)) & (%1-1)
%endmacro
%include "state.inc"
