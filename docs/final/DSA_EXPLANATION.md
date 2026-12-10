# Data structures and algorithms

All seven data structures are custom C++ classes. Space estimates below omit the byte length of stored strings. Actual matching also incurs costs for hashing, image decoding, and open filesystem handles. Each structure has an independent automated suite.

| Structure and file pair in src/core_dsa | Definition and methods | Usage and tradeoffs | Time and space |
| --- | --- | --- | --- |
| Queue, queue.hpp and queue.cpp | Linked FIFO. Queue::enqueue, dequeue and front. | Used for authorized scan requests, coordinator work and dashboard verification jobs. Stable arrival order gives fairness within a queue. | O(1) enqueue/dequeue with head and tail. O(n) storage. |
| Doubly Linked List, doubly_linked_list.hpp and doubly_linked_list.cpp | Nodes point forward and back. DoublyLinkedList::insertEnd, search, remove, forward, backward. | Used by fingerprint buckets for locations and by the snapshot timeline index. Reverse traversal is direct, while random search requires walking nodes. | O(1) end insertion, O(n) search/removal and traversal, O(n) storage. |
| Hash Table, hash_table.hpp and hash_table.cpp | Chained buckets with distinct locations per key. HashTable::insert, search, removeLocation. | Stores exact fingerprint-to-location mappings, resolves enrolled agent IDs and indexes legacy timelines. Collisions and heavily shared keys increase the work. | Expected O(1) key lookup, worst-case O(n). Existing-key insertion can visit k associated locations. O(B + n + L) for buckets, keys and locations. |
| Graph, graph.hpp and graph.cpp | Undirected linked adjacency. Graph::addVertex, addEdge, breadthFirstAll, depthFirstAll, hasCycle. | Builds dashboard lineage from actual saved observations. Edges describe evidence relationships. Vertex lookup uses a linked list. | O(V) lookup, O(V + degree(a) + degree(b)) add edge, O(V + E) BFS/DFS time and storage. |
| General Tree, general_tree.hpp and general_tree.cpp | First-child/next-sibling representation of an arbitrary number of children. GeneralTree::setRoot, addChild, depthFirst and breadthFirst. | Captures the scanner's observed folder hierarchy. Linear ID search makes insertion more expensive for large trees. | O(n) lookup, checked insertion, and traversal. O(n) storage. Structural DFS uses O(1) auxiliary space beyond its output. |
| Binary Heap Priority Queue, priority_queue.hpp and priority_queue.cpp | Growable binary max-heap with FIFO tie break. PriorityQueue::insert, peek, removeHighest. | Implemented and independently tested. Verification scheduling uses FIFO. The heap provides priority selection for a future justified policy. | O(1) peek, amortized O(log n) insert, O(log n) removal and O(n) capacity relative to peak active size. Growth takes O(n) for that insertion. |
| BK-tree, bk_tree.hpp and bk_tree.cpp | Metric tree with edge labels equal to Hamming distance. BKTree::insert and search. | Used for unequal visual image candidates. Helpful with narrow thresholds and well-distributed hashes. A broad query may visit all nodes. | Worst-case linear node visits for lookup plus sorting returned matches. O(nodes + locations) storage. |

## Dry runs

- **Queue.** Enqueue A, B. Dequeue returns A, then B. The tail resets after removing B. **Viva.** Why must an empty queue clear both pointers?
- **Doubly linked list.** Insert end A and B, then insert beginning C. Forward is C, A, B and backward is B, A, C. **Viva.** Which neighbors must change when removing A?
- **Hash table.** Insert fingerprint F with paths A and B. Lookup F returns both. Inserting key G in the same bucket still compares full keys separately. **Viva.** Why does resizing require rehashing?
- **Graph.** Link reference R to observation O, and O to scope S and match M. BFS from R visits R, O, then S and M. **Viva.** Why does the edge O–M convey no transfer direction?
- **General tree.** Give Root two children A and B, and A one child A1. Preorder DFS is Root, A, A1, B. BFS is Root, A, B, A1. **Viva.** How can a folder with many children use fixed-size node links?
- **Priority queue.** Insert routine at 1 and urgent A and B at 10. Removal orders urgent A, urgent B, routine. **Viva.** How do array index formulas find a parent and its children?
- **BK-tree.** A root hash 0000 has a child 0011 at distance 2. A query 0001 with radius 1 can consider both. Another child at distance 4 lies beyond the allowed edge range from the root. **Viva.** Which triangle inequality permits that pruning?

The file scanner uses iterative DFS with guarded directory handles, independent of the GeneralTree traversal methods. Graph BFS uses a FIFO work array and DFS uses mutable stack frames. Graph DFS skips the immediate parent edge during cycle detection. SQLite has its own B-tree indexes for persistence.

The measured 15,000-hash benchmark used 500 queries per radius. At radius 1 the BK-tree took 0.979 ms versus 302.723 ms for linear search. At radius 8 it took 311.256 ms versus 297.271 ms. At 4,000 rows the SQLite append benchmark took 4.694 ms versus 65.712 ms for the snapshot. SQLite full load took 81.683 ms versus 9.305 ms. These are historical measurements from the recorded synthetic datasets. [BK-tree benchmark](../GHOST_COPY_DETECTION.md#measured-benchmark) · [SQLite benchmark](../DATABASE.md#dsa-queries-and-benchmark)
