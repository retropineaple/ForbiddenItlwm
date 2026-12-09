// SPDX-License-Identifier: MIT
// Exact-build x86_64 presence adapter. Fixtures and generated header share bytes.
.text
#ifndef RECEIVER_PAYLOAD_BASE
#define RECEIVER_PAYLOAD_BASE 0x3ce0
#endif
.globl _EmbeddedEntry
_EmbeddedEntry:
    pushq %rbp
    movq %rsp,%rbp
    pushq %rbx
    pushq %r12
    pushq %r14
    pushq %r15
    subq $96,%rsp
    movq 8(%rbp),%r14
    leaq _EmbeddedEntry(%rip),%rbx
    callq Loriginal
    movq %rax,%r12
    movq %rdx,%r15
    subq %rbx,%r14
    cmpq $(0x41fbe3-RECEIVER_PAYLOAD_BASE),%r14
    je Louter
    cmpq $(0x429768-RECEIVER_PAYLOAD_BASE),%r14
    jne Lpreserve
    cmpl $0x0757f8e8,-5(%rbx,%r14)
    jne Lpreserve
    jmp LlastByte
Louter:
    cmpl $0x07f37de8,-5(%rbx,%r14)
    jne Lpreserve
LlastByte:
    cmpb $0,-1(%rbx,%r14)
    jne Lpreserve
Lrefine:
    leaq Limports(%rip),%rsi
    movq %rsp,%rdi
    movl $12,%ecx
Lresolve:
    movslq (%rsi),%rax
    addq %rbx,%rax
    movq (%rax),%rax
    stosq
    addq $4,%rsi
    loop Lresolve
    movq %rsp,%rdi
    movq %r13,%rsi
    movq %r12,%rdx
    movq %r15,%rcx
    callq Lfactory
    jmp Ldone
Lpreserve:
    movq %r12,%rax
    movq %r15,%rdx
Ldone:
    addq $96,%rsp
    popq %r15
    popq %r14
    popq %r12
    popq %rbx
    popq %rbp
    retq
Loriginal:
    .byte 0x55,0x48,0x89,0xe5,0x41,0x57
    .byte 0xe9
    .long (0x49ef66-RECEIVER_PAYLOAD_BASE)-(. - _EmbeddedEntry)-4
Limports:
    .long 0x76f448-RECEIVER_PAYLOAD_BASE // bound objc_msgSend GOT
    .long 0x76f488-RECEIVER_PAYLOAD_BASE // bound objc_release GOT
    .long 0x76b8f0-RECEIVER_PAYLOAD_BASE // bound Foundation.Data bridge GOT
    .long 0x76be80-RECEIVER_PAYLOAD_BASE // NSString class GOT
    .long 0x76be98-RECEIVER_PAYLOAD_BASE // NSUUID class GOT
    .long 0x770238-RECEIVER_PAYLOAD_BASE // NSData class GOT
    .long 0x80cc60-RECEIVER_PAYLOAD_BASE // identifier selector reference
    .long 0x76f468-RECEIVER_PAYLOAD_BASE // objc_opt_isKindOfClass GOT
    .long 0x76f3b0-RECEIVER_PAYLOAD_BASE // objc_alloc GOT
    .long 0x80cc78-RECEIVER_PAYLOAD_BASE // initWithUUIDString: selector reference
    .long 0x80e458-RECEIVER_PAYLOAD_BASE // getUUIDBytes: selector reference
    .long 0x813de8-RECEIVER_PAYLOAD_BASE // initWithBytes:length: selector reference
Lfactory:
    .incbin "compact-factory.bin"

