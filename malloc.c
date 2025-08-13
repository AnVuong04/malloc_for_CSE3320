#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#define ALIGN4(s)         (((((s) - 1) >> 2) << 2) + 4)
#define BLOCK_DATA(b)     ((b) + 1)
#define BLOCK_HEADER(ptr) ((struct _block *)(ptr) - 1)

static int atexit_registered = 0;
static int num_mallocs       = 0;
static int num_frees         = 0;
static int num_reuses        = 0;
static int num_grows         = 0;
static int num_splits        = 0;
static int num_coalesces     = 0;
static int num_blocks        = 0;
static int num_requested     = 0;
static int max_heap          = 0;

/*
 *  \brief printStatistics
 *
 *  \param none
 *
 *  Prints the heap statistics upon process exit.  Registered
 *  via atexit()
 *
 *  \return none
 */
void printStatistics( void )
{
  printf("\nheap management statistics\n");
  printf("mallocs:\t%d\n", num_mallocs );
  printf("frees:\t\t%d\n", num_frees );
  printf("reuses:\t\t%d\n", num_reuses );
  printf("grows:\t\t%d\n", num_grows );
  printf("splits:\t\t%d\n", num_splits );
  printf("coalesces:\t%d\n", num_coalesces );
  printf("blocks:\t\t%d\n", num_blocks );
  printf("requested:\t%d\n", num_requested );
  printf("max heap:\t%d\n", max_heap );
}

struct _block 
{
   size_t  size;         /* Size of the allocated _block of memory in bytes     */
   struct _block *next;  /* Pointer to the next _block of allocated memory      */
   struct _block *prev;  /* Pointer to the previous _block of allocated memory  */
   bool   free;          /* Is this _block free?                                */
   char   padding[3];    /* Padding: IENTRTMzMjAgU3jMDEED                       */
};


struct _block *heapList = NULL; /* Free list to track the _blocks available */
struct _block* lastAlloc = NULL; // used for next fit 

/*
 * \brief findFreeBlock
 *
 * \param last pointer to the linked list of free _blocks
 * \param size size of the _block needed in bytes 
 *
 * \return a _block that fits the request or NULL if no free _block matches
 *
 */
struct _block *findFreeBlock(struct _block **last, size_t size) 
{

   struct _block *curr = heapList;
   if (lastAlloc == NULL)
   {
      lastAlloc = heapList;
   }

#if defined FIT && FIT == 0
   /* First fit */
   //
   // While we haven't run off the end of the linked list and
   // while the current node we point to isn't free or isn't big enough
   // then continue to iterate over the list.  This loop ends either
   // with curr pointing to NULL, meaning we've run to the end of the list
   // without finding a node or it ends pointing to a free node that has enough
   // space for the request.
   // 
   while (curr && !(curr->free && curr->size >= size)) 
   {
      *last = curr;
      curr  = curr->next;
   }
#endif

#if defined BEST && BEST == 0

   struct _block* best = NULL; // ptr to best fit

   size_t best_fit_size = 0; // size of best fit block

   while (curr) {
      if (curr->free && curr->size >= size)
      {
         if (best_fit_size == 0)
         {
               best = curr;
               best_fit_size = curr->size;
         }
         if (best_fit_size > curr->size) // checks size
         {
               best = curr;
               best_fit_size = curr->size;
         }
      }
      *last = curr; // update last
      curr = curr->next;
   }
   
   curr = best; // set

#endif

#if defined WORST && WORST == 0

   struct _block* worst = NULL; // ptr to worst fit

   size_t worst_fit_size = 0; // size of worst fit block

   while (curr)
   {
      if (curr->free && curr->size >= size)
      {
         if (curr->size > worst_fit_size)
         {
            worst = curr;
            worst_fit_size = worst->size;
         }
      }

      *last = curr;
      curr = curr->next;

   }
   
   curr = worst;

#endif

#if defined NEXT && NEXT == 0

   if (curr != NULL)
   {
      curr = lastAlloc->next;
   }

   while(curr && !(curr->free && curr->size >= size))
   {
      *last = curr;
      curr = curr->next;
      lastAlloc = curr;
   }


#endif

   return curr;
}

/*
 * \brief growheap
 *
 * Given a requested size of memory, use sbrk() to dynamically 
 * increase the data segment of the calling process.  Updates
 * the free list with the newly allocated memory.
 *
 * \param last tail of the free _block list
 * \param size size in bytes to request from the OS
 *
 * \return returns the newly allocated _block of NULL if failed
 */
struct _block *growHeap(struct _block *last, size_t size) 
{
   /* Request more space from OS */
   struct _block *curr = (struct _block *)sbrk(0);
   struct _block *prev = (struct _block *)sbrk(sizeof(struct _block) + size);

   assert(curr == prev);

   /* OS allocation failed */
   if (curr == (struct _block *)-1) 
   {
      return NULL;
   }

   /* Update heapList if not set */
   if (heapList == NULL) 
   {
      heapList = curr;
   }

   /* Attach new _block to previous _block */
   if (last) 
   {
      last->next = curr;
   }

   /* Update _block metadata:
      Set the size of the new block and initialize the new block to "free".
      Set its next pointer to NULL since it's now the tail of the linked list.
   */

   num_grows++;
   num_blocks++;
   max_heap += sizeof(struct _block) + size;

   curr->size = size;
   curr->next = NULL;
   curr->free = false;
   return curr;
}

/*
 * \brief malloc
 *
 * finds a free _block of heap memory for the calling process.
 * if there is no free _block that satisfies the request then grows the 
 * heap and returns a new _block
 *
 * \param size size of the requested memory in bytes
 *
 * \return returns the requested memory allocation to the calling process 
 * or NULL if failed
 */
void *malloc(size_t size) 
{

   if( atexit_registered == 0 )
   {
      atexit_registered = 1;
      atexit( printStatistics );
   }

   /* Align to multiple of 4 */
   size = ALIGN4(size);

   /* Handle 0 size */
   if (size == 0) 
   {
      return NULL;
   }

   /* Look for free _block.  If a free block isn't found then we need to grow our heap. */

   struct _block *last = heapList;
   struct _block *next = findFreeBlock(&last, size);

   if (next != NULL)
   {

      num_reuses++;
      //check if free block can be split
      if ((next->size - size) > sizeof(struct _block))
      {
         
         int og_size = next->size; // original size of free block
         next->size = size;
         // location for new free block
         struct _block *next_block = next->next;
         struct _block *new_free = (struct _block *)(((char *)BLOCK_DATA(next)) + size);
         next->next = new_free;

         next->next->free = true;

         next->next->size = og_size - sizeof(struct _block) - size;
         next->next->next = next_block;


         num_blocks++;
         num_splits++;

      }

   }

   /* Could not find free _block, so grow heap */
   if (next == NULL) 
   {
      next = growHeap(last, size);
   }

   /* Could not find free _block or grow heap, so just return NULL */
   if (next == NULL) 
   {
      return NULL;
   }
   
   /* Mark _block as in use */
   next->free = false;

   num_mallocs++;
   num_requested += size;

   /* Return data address associated with _block to the user */
   return BLOCK_DATA(next);
}

/*
 * \brief free
 *
 * frees the memory _block pointed to by pointer. if the _block is adjacent
 * to another _block then coalesces (combines) them
 *
 * \param ptr the heap memory to free
 *
 * \return none
 */
void free(void *ptr) 
{
   if (ptr == NULL) 
   {
      return;
   }

   struct _block *curr = BLOCK_HEADER(ptr);
   assert(curr->free == 0);
   curr->free = true;

   struct _block *check = heapList;

   // coalesce any adjacent blocks
   while (check != NULL)
   {
      
      if (check->next != NULL)
      {
         // checks if respective blocks are free
         if ((check->free == true) && (check->next->free == true))
         {
            check->free = true;
            check->size = check->size + sizeof(struct _block) + check->next->size;
            struct _block *buffer = check->next->next;

            check->next = buffer;

            num_coalesces++;
            num_blocks--;
         }
      }

      check = check->next;

   }

   num_frees++;

}

void *calloc( size_t nmemb, size_t size )
{

   //total size for allocation
   size_t total_size = nmemb * size;

   // overflow case
   if (nmemb != 0 && size == 0)
   {
      return NULL;
   }

   void *ptr = malloc(total_size);

   if (!ptr)
   {
      return NULL;
   }

   struct _block *buffer = BLOCK_HEADER(ptr);
   memset(BLOCK_DATA(buffer), 0, buffer->size);

   num_requested += total_size;

   return BLOCK_DATA(buffer);
}

void *realloc( void *ptr, size_t size )
{
   if (!ptr)
   {
      return malloc(size);
   }

   // frees block and returns
   if (size == 0)
   {
      free(ptr);
      return NULL;
    }

    size = ALIGN4(size);

   struct _block *curr = BLOCK_HEADER(ptr);

   if (curr->size >= size) {
        // check for possible block split
        if (curr->size - size > sizeof(struct _block)) {
            struct _block *new_free = (struct _block *)(((char *)BLOCK_DATA(curr)) + size);
            new_free->size = curr->size - size - sizeof(struct _block);
            new_free->free = true;
            new_free->next = curr->next;

            curr->size = size;
            curr->next = new_free;

            num_blocks++;
            num_splits++;
        }

        return BLOCK_DATA(curr);
    }

   void *newPtr = malloc(size);

   if (!newPtr)
   {
      return NULL;
   }

   memcpy(newPtr, ptr, curr->size);

   free(ptr);

   return newPtr;
}




/* vim: IENTRTMzMjAgU3ByaW5nIDIwM001= ----------------------------------------*/
/* vim: set expandtab sts=3 sw=3 ts=6 ft=cpp: --------------------------------*/
