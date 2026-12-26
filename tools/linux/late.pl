#!/usr/bin/perl
# Lets a program call libraries that may be missing where it runs: late.pl ARCH LISTS OUT ARCHIVE_SYMBOLS...
# LISTS is a folder with a file for each library, named as it, of the functions it has (as `nm -D` prints them), and `libs`, tools/linux/libs.
# ARCHIVE_SYMBOLS are lists of `nm` of what goes into the program. Each function of a `use` library that is called gets a few
# instructions of that name in OUT.s, which jump to the real one; the first call of any loads the library. `vein_has_NAME()` answers the
# library's handle, or 0 where it is not installed: ask before the first call, for a call without the library ends the program with a line
# in its log. OUT.used names the libraries that something calls.
use strict; use warnings;
my ($arch, $lists, $out, @in) = @ARGV;
my (@libs, %asked, %own, %of);
open my $l, '<', "$lists/libs" or die "late: $lists/libs: $!";
while (<$l>) { s/#.*//; my ($how, $so, $deb, $name) = split or next; push @libs, { how => $how, so => $so, name => $name } }
for my $f (@in) {
  open my $h, '<', $f or die "late: $f: $!";
  while (<$h>) { my ($n, $t) = /^(\S+) ([A-Za-z])\b/ or next; if ($t eq 'U') { $asked{$n} = 1 } elsif ($t =~ /[A-Z]/) { $own{$n} = 1 } }
}
for my $lib (@libs) {
  open my $h, '<', "$lists/$lib->{so}" or die "late: $lists/$lib->{so}: $!";
  while (<$h>) {
    my ($n, $t) = /^([^\s@]+)\S* ([A-Za-z])/ or next;
    next if $t eq 'U' || !$asked{$n} || $own{$n} || $of{$n};
    $of{$n} = $lib;
    next if $lib->{how} ne 'use';
    die "late: $n of $lib->{so} is not a function, and only functions can be loaded later. Ask dlsym for it.\n" if $t !~ /[TiW]/;
    push @{$lib->{calls}}, $n;
  }
}
my $arm = $arch eq 'arm64';
my ($text, $names, $slots, $n) = ('', '', '', 0);
sub addr { my ($r, $s) = @_; $arm ? "\tadrp $r, $s\n\tadd $r, $r, :lo12:$s\n" : "\tleaq $s(%rip), $r\n" }
sub begin { my ($s, $seen) = @_; "\t.section .text.$s,\"ax\",\@progbits\n\t.p2align 4\n\t.globl $s\n\t.hidden $s\n\t.type $s, \@function\n$s:\n" }
for my $i (0 .. $#libs) {
  my $lib = $libs[$i]; next if $lib->{how} ne 'use';
  my $has = "vein_has_$lib->{name}";
  next unless $asked{$has} || $lib->{calls};
  $names .= "vein_so_$i:\t.asciz \"$lib->{so}\"\n"; $slots .= "vein_handle_$i:\t.quad 0\n";
  # RTLD_NOW | RTLD_GLOBAL: its plugins and what else is loaded take the same one.
  $text .= begin($has) . ($arm
    ? "\tstp x29, x30, [sp, #-32]!\n\tmov x29, sp\n\tstr x19, [sp, #16]\n" . addr('x19', "vein_handle_$i") . "\tldr x0, [x19]\n\tcbnz x0, 1f\n" . addr('x0', "vein_so_$i") . "\tmov w1, #0x102\n\tbl dlopen\n\tstr x0, [x19]\n1:\tldr x19, [sp, #16]\n\tldp x29, x30, [sp], #32\n\tret\n"
    : "\tmovq vein_handle_$i(%rip), %rax\n\ttestq %rax, %rax\n\tjne 1f\n\tsubq \$8, %rsp\n" . addr('%rdi', "vein_so_$i") . "\tmovl \$0x102, %esi\n\tcall dlopen\@PLT\n\tmovq %rax, vein_handle_$i(%rip)\n\taddq \$8, %rsp\n1:\tret\n");
  for my $f (@{$lib->{calls} || []}) {
    $names .= "vein_name_$n:\t.asciz \"$f\"\n"; $slots .= "vein_late_$n:\t.quad vein_first_$n\n";
    $text .= begin($f) . ($arm ? "\tadrp x16, vein_late_$n\n\tldr x16, [x16, :lo12:vein_late_$n]\n\tbr x16\n" : "\tjmpq *vein_late_$n(%rip)\n");
    # What finds the function: where to look, its name, and where to keep it.
    $text .= "vein_first_$n:\n" . ($arm ? addr('x16', $has) . addr('x17', "vein_name_$n") . addr('x15', "vein_late_$n") . "\tb vein_late_find\n"
      : "\tleaq $has(%rip), %r11\n\tpushq %r11\n\tleaq vein_name_$n(%rip), %r11\n\tpushq %r11\n\tleaq vein_late_$n(%rip), %r11\n\tpushq %r11\n\tjmp vein_late_find\n");
    $n++;
  }
}
if ($n) {
  $names .= "vein_late_says:\t.asciz \"vein: %s was called, but the library it is in is not installed\\n\"\n";
  # Keeps all that a call may bring, finds the function, and goes on to it as if nothing had been.
  $text .= begin('vein_late_find') . ($arm ? <<A : <<X);
	stp x29, x30, [sp, #-240]!
	mov x29, sp
	stp x0, x1, [sp, #16]
	stp x2, x3, [sp, #32]
	stp x4, x5, [sp, #48]
	stp x6, x7, [sp, #64]
	stp x8, x15, [sp, #80]
	str x17, [sp, #96]
	stp q0, q1, [sp, #112]
	stp q2, q3, [sp, #144]
	stp q4, q5, [sp, #176]
	stp q6, q7, [sp, #208]
	blr x16
	cbz x0, 1f
	ldr x1, [sp, #96]
	bl dlsym
	cbz x0, 1f
	mov x16, x0
	ldp x8, x15, [sp, #80]
	str x16, [x15]
	ldp q0, q1, [sp, #112]
	ldp q2, q3, [sp, #144]
	ldp q4, q5, [sp, #176]
	ldp q6, q7, [sp, #208]
	ldp x0, x1, [sp, #16]
	ldp x2, x3, [sp, #32]
	ldp x4, x5, [sp, #48]
	ldp x6, x7, [sp, #64]
	ldp x29, x30, [sp], #240
	br x16
1:	ldr x2, [sp, #96]
	adrp x1, vein_late_says
	add x1, x1, :lo12:vein_late_says
	mov w0, #2
	bl dprintf
	bl abort
A
	pushq %rbp
	movq %rsp, %rbp
	pushq %rax
	pushq %rdi
	pushq %rsi
	pushq %rdx
	pushq %rcx
	pushq %r8
	pushq %r9
	pushq %r10
	subq \$144, %rsp
	andq \$-16, %rsp
	movups %xmm0, (%rsp)
	movups %xmm1, 16(%rsp)
	movups %xmm2, 32(%rsp)
	movups %xmm3, 48(%rsp)
	movups %xmm4, 64(%rsp)
	movups %xmm5, 80(%rsp)
	movups %xmm6, 96(%rsp)
	movups %xmm7, 112(%rsp)
	callq *24(%rbp)
	testq %rax, %rax
	je 1f
	movq %rax, %rdi
	movq 16(%rbp), %rsi
	call dlsym\@PLT
	testq %rax, %rax
	je 1f
	movq 8(%rbp), %r11
	movq %rax, (%r11)
	movq %rax, 24(%rbp)
	movups (%rsp), %xmm0
	movups 16(%rsp), %xmm1
	movups 32(%rsp), %xmm2
	movups 48(%rsp), %xmm3
	movups 64(%rsp), %xmm4
	movups 80(%rsp), %xmm5
	movups 96(%rsp), %xmm6
	movups 112(%rsp), %xmm7
	movq -8(%rbp), %rax
	movq -16(%rbp), %rdi
	movq -24(%rbp), %rsi
	movq -32(%rbp), %rdx
	movq -40(%rbp), %rcx
	movq -48(%rbp), %r8
	movq -56(%rbp), %r9
	movq -64(%rbp), %r10
	movq %rbp, %rsp
	popq %rbp
	leaq 16(%rsp), %rsp
	retq
1:	movq 16(%rbp), %rdx
	leaq vein_late_says(%rip), %rsi
	movl \$2, %edi
	xorl %eax, %eax
	call dprintf\@PLT
	call abort\@PLT
X
}
open my $o, '>', "$out.s" or die "late: $out.s: $!";
print $o "// Written by tools/linux/late.pl.\n$text\t.section .rodata.vein_late,\"a\",\@progbits\n$names\t.section .data.vein_late,\"aw\",\@progbits\n\t.p2align 3\n$slots\t.section .note.GNU-stack,\"\",\@progbits\n";
open my $u, '>', "$out.used" or die "late: $out.used: $!";
print $u map { "$_->{so}\n" } grep { $_->{how} eq 'use' && ($_->{calls} || $asked{"vein_has_$_->{name}"}) } @libs;
