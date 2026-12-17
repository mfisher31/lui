# Memory management

Memory is managed by a **tracing garbage collector**. An object is never freed while it can still be reached. Collection work only happens when something is allocated, so code that doesn't allocate never triggers the collector. The host program controls when collection runs, for example between audio blocks.
