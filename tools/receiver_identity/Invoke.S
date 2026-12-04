// SPDX-License-Identifier: MIT
.text
.globl _EmbeddedFixtureInvoke
_EmbeddedFixtureInvoke:
    pushq %r13
    movq %rsi,%r13
    callq *%rdi
    popq %r13
    retq
