#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "date.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "sysinfo.h"

uint64
sys_exit(void)
{
  int n;
  if (argint(0, &n) < 0)
    return -1;
  exit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return fork();
}

uint64
sys_wait(void)
{
  uint64 p;
  if (argaddr(0, &p) < 0)
    return -1;
  return wait(p);
}

uint64
sys_sbrk(void)
{
  int addr;
  int n;

  if (argint(0, &n) < 0)
    return -1;
  addr = myproc()->sz;
  if (growproc(n) < 0)
    return -1;
  return addr;
}

uint64
sys_sleep(void)
{
  int n;
  uint ticks0;

  if (argint(0, &n) < 0)
    return -1;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n)
  {
    if (myproc()->killed)
    {
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  if (argint(0, &pid) < 0)
    return -1;
  return kill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_trace(void)
{
  int mask;

  // อ่านอาร์กิวเมนต์ตัวที่ 0 (ค่า mask) ที่ส่งมาจาก user space
  if (argint(0, &mask) < 0)
    return -1;

  // นำค่า mask ไปบันทึกเก็บไว้ในตัวแปรประจำ Process Current
  myproc()->trace_mask = mask;

  return 0;
}
uint64 sys_sysinfo(void)
{
  uint64 addr;
  struct sysinfo info; // ✅ สร้างตัวแปรไว้ใน Stack ได้เลย ไม่ต้อง allocate เพิ่ม
  struct proc *p = myproc();

  // 1. ดึง Pointer Address ฝั่ง User ที่ส่งเข้ามาใน Argument ตัวที่ 0
  if (argaddr(0, &addr) < 0)
    return -1;
  // 2. คำนวณค่าแล้วยัดใส่ struct info
  info.freemem = freeinfo();
  info.nproc = count_process();

  if (copyout(p->pagetable, addr, (char *)&info, sizeof(info)) == -1)
    return -1;
  return 0;
}