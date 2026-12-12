// Buffer cache.
//
// The buffer cache is a linked list of buf structures holding
// cached copies of disk block contents.  Caching disk blocks
// in memory reduces the number of disk reads and also provides
// a synchronization point for disk blocks used by multiple processes.
//
// Interface:
// * To get a buffer for a particular disk block, call bread.
// * After changing buffer data, call bwrite to write it to disk.
// * When done with the buffer, call brelse.
// * Do not use the buffer after calling brelse.
// * Only one process at a time can use a buffer,
//     so do not keep them longer than necessary.

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

#define NBUCKET 13
struct bucket
{
  struct spinlock lock;
  struct buf *head;
};
struct
{
  struct spinlock lock;
  struct buf buf[NBUF];

  // Linked list of all buffers, through prev/next.
  // Sorted by how recently the buffer was used.
  // head.next is most recent, head.prev is least.

  struct bucket buckets[NBUCKET];
} bcache;

void binit(void)
{
  struct buf *b;

  initlock(&bcache.lock, "bcache");
  for (int i = 0; i < NBUCKET; i++)
  {
    initlock(&bcache.buckets[i].lock, "bcache.bucket");
    bcache.buckets[i].head = 0;
  }
  for (b = bcache.buf; b < bcache.buf + NBUF; b++)
  {
    int i = (b - bcache.buf) % NBUCKET;

    // Create linked list of buffers
    b->next = bcache.buckets[i].head;
    bcache.buckets[i].head = b;
    initsleeplock(&b->lock, "buffer");
  }
}

// Look through buffer cache for block on device dev.
// If not found, allocate a buffer.
// In either case, return locked buffer.
static struct buf *
bget(uint dev, uint blockno)
{
  struct buf *b;

  int i = (dev + blockno) % NBUCKET;
  // Is the block already cached?

  acquire(&bcache.buckets[i].lock);
  for (b = bcache.buckets[i].head; b != 0; b = b->next)
  {
    if (b->dev == dev && b->blockno == blockno)
    {
      b->refcnt++;
      release(&bcache.buckets[i].lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  release(&bcache.buckets[i].lock);
  // Not cached.
  // Recycle the least recently used (LRU) unused buffer.
  acquire(&bcache.lock);

  acquire(&bcache.buckets[i].lock);

  // ตรวจซ้ำ เผื่อ CPU อื่นเพิ่ม block นี้ระหว่างที่เรารอ
  for (b = bcache.buckets[i].head; b != 0; b = b->next)
  {
    if (b->dev == dev && b->blockno == blockno)
    {
      b->refcnt++;
      release(&bcache.buckets[i].lock);
      release(&bcache.lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  struct buf *victim = 0;
  struct buf *victim_prev = 0;
  int victim_j = -1;
  for (int j = 0; j < NBUCKET; j++)
  {
    struct buf *prev = 0;
    if (i != j)
    {
      acquire(&bcache.buckets[j].lock);
    }
    for (b = bcache.buckets[j].head; b != 0; b = b->next)
    {

      if (b->refcnt == 0)
      {
        if (victim == 0 || b->timestamp < victim->timestamp)
        {
          if (victim_j != -1 && victim_j != i && victim_j != j)
          {
            release(&bcache.buckets[victim_j].lock);
          }
          victim_j = j;
          victim = b;
          victim_prev = prev;
        }
      }

      prev = b;
    }
    if (i != j && j != victim_j)
    {
      release(&bcache.buckets[j].lock);
    }
  }
  if (victim == 0)
    panic("bget: no buffers");
  if (victim_prev == 0)
  {
    bcache.buckets[victim_j].head = victim->next;
  }
  else
  {
    victim_prev->next = victim->next;
  }
  victim->dev = dev;
  victim->blockno = blockno;
  victim->valid = 0;
  victim->refcnt = 1;

  victim->next = bcache.buckets[i].head;
  bcache.buckets[i].head = victim;
  if (i != victim_j)
  {
    release(&bcache.buckets[victim_j].lock);
  }
  release(&bcache.buckets[i].lock);

  release(&bcache.lock);
  acquiresleep(&victim->lock);
  return victim;
}

// Return a locked buf with the contents of the indicated block.
struct buf *
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if (!b->valid)
  {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// Write b's contents to disk.  Must be locked.
void bwrite(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// Release a locked buffer.
// Move to the head of the most-recently-used list.
void brelse(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  // acquire(&bcache.lock);
  int i = (b->dev + b->blockno) % NBUCKET;

  acquire(&bcache.buckets[i].lock);

  b->refcnt--;
  if (b->refcnt == 0)
  {
    // // no one is waiting for it.
    // b->next->prev = b->prev;
    // b->prev->next = b->next;
    // b->next = bcache.head.next;
    // b->prev = &bcache.head;
    // bcache.head.next->prev = b;
    // // bcache.head.next = b;
    // acquire(&tickslock);
    // uint now = ticks;
    // release(&tickslock);
    b->timestamp = ticks;
  }

  // release(&bcache.lock);

  release(&bcache.buckets[i].lock);
}

void bpin(struct buf *b)
{
  int i = (b->dev + b->blockno) % NBUCKET;

  acquire(&bcache.buckets[i].lock);

  b->refcnt++;
  release(&bcache.buckets[i].lock);
}

void bunpin(struct buf *b)
{
  int i = (b->dev + b->blockno) % NBUCKET;
  acquire(&bcache.buckets[i].lock);

  b->refcnt--;
  release(&bcache.buckets[i].lock);
}
