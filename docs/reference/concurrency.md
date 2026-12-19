# Concurrency

**Status:** planned. Nothing on this page is built yet, apart from states themselves: any number of `lui::State`s can exist, each used by one thread at a time.

## Coroutines

A coroutine is a function that can suspend itself partway through and later continue from the same point.

- Coroutines are **stackful**: a coroutine can suspend from inside any function it calls, not only from its own body.
- *Resuming* a coroutine runs it until it suspends or returns. *Suspending* gives control, and optionally a value, back to whoever resumed it.
- Resuming and suspending never allocate. Creating a coroutine allocates, so realtime code creates its coroutines ahead of time and resumes them as needed.
- A coroutine that has returned can't be resumed again; trying is a runtime error.

```
# Illustrative only: coroutine syntax isn't decided yet
var sequence = <coroutine> (
    play (60); <suspend until 1 beat>
    play (64); <suspend until 1 beat>
    play (67)
)
```

## Threads

Script code runs in parallel by giving each thread its own `lui::State`.

- States share nothing: each has its own globals, heap, garbage collector and string table. A value from one state can't be used directly in another.
- States communicate by sending messages. Sending a value copies it into the receiving state. Tables are copied deeply, and values that can't be copied, such as functions and coroutines, can't be sent.
- Message queues are lock-free, so sending and receiving don't block. A state on a realtime audio thread can exchange messages with a state on another thread.

## Promises and Futures

A promise holds a value that arrives later.

- Promises are a library type built on coroutines. Waiting for a promise suspends the current coroutine, which is resumed when the value arrives.
- The host program runs the event loop that resumes waiting coroutines, for example once per audio block.
