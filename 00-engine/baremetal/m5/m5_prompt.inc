; ============================================================================
; m5/m5_prompt.inc: Qwen3.5 ChatML prompt builder for the M5 engine blob
; (m5/bm_qwen35_main.asm) and the host serialization/tokenization tests.
;
; Matches the Qwen3.5 tokenizer.chat_template for the bounded tool loop:
;   - every message: <|im_start|>ROLE\n CONTENT <|im_end|>\n
;   - an assistant message after the last real user query carries the empty
;     think block (tok_think, "\n\n", tok_think_end, "\n\n") before its content;
;   - the generation prompt is the same assistant turn prefix;
;   - content is encoded with encode_raw so the added tokens (<tool_call>,
;     </tool_call>, <tool_response>, </tool_response>) stay single vocab ids.
; Tool definitions, assistant tool_calls XML history and <tool_response> turns
; are rendered by net/http_openai.inc (BM_M5).
; ============================================================================
%ifndef HTTP_MSG_ENTRY_SZ
%define HTTP_MSG_ENTRY_SZ 24
%endif
%ifndef M5_TEXT_CAP
%define M5_TEXT_CAP 262144
%endif

section .bss
m5_tool_run:  resb 1                   ; an open user envelope holds tool results
m5_cur_tool:  resb 1                   ; current message is a <tool_response> user turn

section .rodata
k_role_sys:   db "system",10
k_role_user:  db "user",10
k_role_asst:  db "assistant",10
k_lf:         db 10
k_double_lf:  db 10,10
k_tr_open_m5:  db "<tool_response>"
k_tr_close_m5: db "</tool_response>"

section .text
; m5_push_msg(rdi = out_cur, esi = role 0=sys/1=user/2=asst, rdx = text, rcx = len)
; -> rdi = updated out_cur.  Content is encoded with encode_raw (added tokens
; stay single ids; ordinary text is unchanged).
m5_push_msg:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdx                         ; text ptr
    mov rbp,rcx                         ; text len
    mov ebx,esi                         ; role
    mov eax,[rel tok_start]
    stosd
    cmp ebx,0
    je .sys
    cmp ebx,2
    je .asst
    lea rsi,[rel k_role_user]
    mov edx,5
    jmp .role
.sys:
    lea rsi,[rel k_role_sys]
    mov edx,7
    jmp .role
.asst:
    lea rsi,[rel k_role_asst]
    mov edx,10
.role:
    call encode_text
    test rbp,rbp
    jz .end_msg
    mov rsi,r15
    mov rdx,rbp
    call encode_raw
.end_msg:
    mov eax,[rel tok_end]
    stosd
    lea rsi,[rel k_lf]
    mov edx,1
    call encode_text
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_think(rdi = out_cur) -> rdi = updated: empty think block
; (tok_think, "\n\n", tok_think_end, "\n\n").
m5_push_think:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov eax,[rel tok_think]
    stosd
    lea rsi,[rel k_double_lf]
    mov edx,2
    call encode_text
    mov eax,[rel tok_think_end]
    stosd
    lea rsi,[rel k_double_lf]
    mov edx,2
    call encode_text
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_asst_nothink(rdi = out_cur) -> rdi = updated:
; <|im_start|>assistant\n + empty think block.
m5_push_asst_nothink:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov eax,[rel tok_start]
    stosd
    lea rsi,[rel k_role_asst]
    mov edx,10
    call encode_text
    call m5_push_think
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_asst_msg(rdi = out_cur, rdx = text, rcx = len) -> rdi = updated:
; <|im_start|>assistant\n + empty think block + content + <|im_end|>\n
; (Qwen3.5 template for an assistant message after the last user query).
m5_push_asst_msg:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdx
    mov rbp,rcx
    call m5_push_asst_nothink
    test rbp,rbp
    jz .end_msg
    mov rsi,r15
    mov rdx,rbp
    call encode_raw
.end_msg:
    mov eax,[rel tok_end]
    stosd
    lea rsi,[rel k_lf]
    mov edx,1
    call encode_text
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_user_open(rdi = out_cur, rdx = text, rcx = len) -> rdi = updated:
; <|im_start|>user\n + content (no <|im_end|>; consecutive tool results share
; one user envelope in the Qwen3.5 template).
m5_push_user_open:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdx
    mov rbp,rcx
    mov eax,[rel tok_start]
    stosd
    lea rsi,[rel k_role_user]
    mov edx,5
    call encode_text
    test rbp,rbp
    jz .done
    mov rsi,r15
    mov rdx,rbp
    call encode_raw
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_user_cont(rdi = out_cur, rdx = text, rcx = len) -> rdi = updated:
; "\n" + content, for the next tool result in an open user envelope.
m5_push_user_cont:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r15,rdx
    mov rbp,rcx
    lea rsi,[rel k_lf]
    mov edx,1
    call encode_text
    test rbp,rbp
    jz .done
    mov rsi,r15
    mov rdx,rbp
    call encode_raw
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_push_turn_end(rdi = out_cur) -> rdi = updated: <|im_end|>\n
m5_push_turn_end:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov eax,[rel tok_end]
    stosd
    lea rsi,[rel k_lf]
    mov edx,1
    call encode_text
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret

; m5_next_tool_resp: eax = 1 when message rbx+1 (r12 = msgs, r13 = count) is a
; user <tool_response> turn. Preserves rdi and rbp.
m5_next_tool_resp:
    push rdx
    push rcx
    push rsi
    lea rax,[rbx+1]
    cmp rax,r13
    jae .no
    imul rax,rax,HTTP_MSG_ENTRY_SZ
    lea rsi,[r12+rax]
    cmp dword [rsi],1
    jne .no
    mov rdx,[rsi+8]
    mov rcx,[rsi+16]
    call m5_is_tool_response
    pop rsi
    pop rcx
    pop rdx
    ret
.no:
    xor eax,eax
    pop rsi
    pop rcx
    pop rdx
    ret

; m5_is_tool_response(rdx = text, rcx = len) -> eax = 1 when the trimmed text
; starts with "<tool_response>" and ends with "</tool_response>".
m5_is_tool_response:
    mov rsi,rdx
    lea r8,[rdx+rcx]
.trim_l:
    cmp rsi,r8
    jae .no
    movzx eax,byte [rsi]
    cmp al,0x20
    ja .trim_r
    inc rsi
    jmp .trim_l
.trim_r:
    cmp r8,rsi
    jbe .no
    movzx eax,byte [r8-1]
    cmp al,0x20
    ja .check
    dec r8
    jmp .trim_r
.check:
    mov rax,r8
    sub rax,rsi
    cmp rax,15+16
    jb .no
    lea r9,[rel k_tr_open_m5]
    xor eax,eax
.pfx:
    mov r10b,[rsi+rax]
    cmp r10b,[r9+rax]
    jne .no
    inc eax
    cmp eax,15
    jb .pfx
    lea r9,[rel k_tr_close_m5]
    lea rdx,[r8-16]
    xor eax,eax
.sfx:
    mov r10b,[rdx+rax]
    cmp r10b,[r9+rax]
    jne .no
    inc eax
    cmp eax,16
    jb .sfx
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; m5_build_prompt(rdi = msgs ptr, rsi = count, rdx = out_ids base) -> rax = end ptr
; Messages are {dq role; dq text_ptr; dq text_len} (HTTP_MSG_ENTRY_SZ = 24).
; Stops adding messages at M5_TEXT_CAP - 64 tokens, then appends the generation
; prompt.
m5_build_prompt:
    push rbx
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov r12,rdi
    mov r13,rsi
    mov r14,rdx
    mov rdi,rdx
    mov byte [rel m5_tool_run],0
    ; last_query_index = last user (role 1) message that is not a tool response
    mov r15,-1
    xor ebx,ebx
.scan:
    cmp rbx,r13
    jae .scan_done
    imul rax,rbx,HTTP_MSG_ENTRY_SZ
    lea rbp,[r12+rax]
    cmp dword [rbp],1
    jne .scan_next
    mov rdx,[rbp+8]
    mov rcx,[rbp+16]
    call m5_is_tool_response
    test eax,eax
    jnz .scan_next
    mov r15,rbx
.scan_next:
    inc rbx
    jmp .scan
.scan_done:
    xor ebx,ebx
.msg_lp:
    cmp rbx,r13
    jae .msg_done
    imul rax,rbx,HTTP_MSG_ENTRY_SZ
    lea rbp,[r12+rax]
    mov byte [rel m5_cur_tool],0
    mov esi,[rbp]
    cmp esi,1
    jne .not_toolchk
    mov rdx,[rbp+8]
    mov rcx,[rbp+16]
    call m5_is_tool_response
    mov [rel m5_cur_tool],al
.not_toolchk:
    mov esi,[rbp]
    mov rdx,[rbp+8]
    mov rcx,[rbp+16]
    mov rax,rdi
    sub rax,r14
    shr rax,2
    mov r8d,M5_TEXT_CAP - 64
    cmp rax,r8
    jae .msg_done
    sub r8,rax
    cmp rcx,r8
    jbe .len_ok
    mov rcx,r8
.len_ok:
    cmp byte [rel m5_cur_tool],0
    jne .tool_resp
    cmp esi,2
    jne .normal
    cmp rbx,r15
    jbe .normal
    call m5_push_asst_msg
    jmp .next
.normal:
    call m5_push_msg
    jmp .next
.tool_resp:
    cmp byte [rel m5_tool_run],0
    jne .tool_cont
    mov byte [rel m5_tool_run],1
    call m5_push_user_open
    jmp .tool_check_next
.tool_cont:
    call m5_push_user_cont
.tool_check_next:
    call m5_next_tool_resp
    test eax,eax
    jnz .next
    call m5_push_turn_end
    mov byte [rel m5_tool_run],0
.next:
    inc rbx
    jmp .msg_lp
.msg_done:
    cmp byte [rel m5_tool_run],0
    je .no_open_end
    call m5_push_turn_end
    mov byte [rel m5_tool_run],0
.no_open_end:
    call m5_push_asst_nothink
    mov rax,rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
