// Calls arrive here from the patched C library: stub (saves x29,x30) -> common (saves x16,x17) -> rt_entry. Everything but x0 is kept.
#ifdef __APPLE__
#define rt_entry _rt_entry
#define rt_jump _rt_jump
#define rt_sys _rt_sys
#endif
.text
// rt_entry stays the first thing in the text: the stubs made by Firmware.kt know its address
.global rt_entry
rt_entry:
  sub sp,sp,#176
  stp x0,x1,[sp]
  stp x2,x3,[sp,#16]
  stp x4,x5,[sp,#32]
  stp x6,x7,[sp,#48]
  stp x8,x9,[sp,#64]
  stp x10,x11,[sp,#80]
  stp x12,x13,[sp,#96]
  stp x14,x15,[sp,#112]
  stp x18,x30,[sp,#144]
  mrs x9,nzcv
  str x9,[sp,#160]
  mov x0,sp
#ifdef __APPLE__
  // Darwin calls into libSystem can use all SIMD registers.
  sub sp,sp,#528
  stp q0,q1,[sp,#0]
  stp q2,q3,[sp,#32]
  stp q4,q5,[sp,#64]
  stp q6,q7,[sp,#96]
  stp q8,q9,[sp,#128]
  stp q10,q11,[sp,#160]
  stp q12,q13,[sp,#192]
  stp q14,q15,[sp,#224]
  stp q16,q17,[sp,#256]
  stp q18,q19,[sp,#288]
  stp q20,q21,[sp,#320]
  stp q22,q23,[sp,#352]
  stp q24,q25,[sp,#384]
  stp q26,q27,[sp,#416]
  stp q28,q29,[sp,#448]
  stp q30,q31,[sp,#480]
  mrs x10,fpcr
  mrs x11,fpsr
  str x10,[sp,#512]
  str x11,[sp,#520]
#endif
  bl rt_sys
#ifdef __APPLE__
  ldr x10,[sp,#512]
  ldr x11,[sp,#520]
  msr fpcr,x10
  msr fpsr,x11
  ldp q0,q1,[sp,#0]
  ldp q2,q3,[sp,#32]
  ldp q4,q5,[sp,#64]
  ldp q6,q7,[sp,#96]
  ldp q8,q9,[sp,#128]
  ldp q10,q11,[sp,#160]
  ldp q12,q13,[sp,#192]
  ldp q14,q15,[sp,#224]
  ldp q16,q17,[sp,#256]
  ldp q18,q19,[sp,#288]
  ldp q20,q21,[sp,#320]
  ldp q22,q23,[sp,#352]
  ldp q24,q25,[sp,#384]
  ldp q26,q27,[sp,#416]
  ldp q28,q29,[sp,#448]
  ldp q30,q31,[sp,#480]
  add sp,sp,#528
#endif
  ldr x9,[sp,#160]
  msr nzcv,x9
  ldr x1,[sp,#8]
  ldp x2,x3,[sp,#16]
  ldp x4,x5,[sp,#32]
  ldp x6,x7,[sp,#48]
  ldp x8,x9,[sp,#64]
  ldp x10,x11,[sp,#80]
  ldp x12,x13,[sp,#96]
  ldp x14,x15,[sp,#112]
  ldp x18,x30,[sp,#144]
  add sp,sp,#176
  ldp x16,x17,[sp],#16
  ret
#ifndef __APPLE__
.global _start
_start: mov x29,#0
  mov x30,#0
  mov x0,sp
  and sp,x0,#-16
  b rt_main
#endif
.global rt_jump
rt_jump: mov sp,x0
  mov x16,x1
  mov x0,#0
  mov x1,#0
  mov x2,#0
  mov x29,#0
  mov x30,#0
  br x16
#ifndef __APPLE__
.global rt_sigreturn
rt_sigreturn: mov x8,#139
  svc #0

#endif
