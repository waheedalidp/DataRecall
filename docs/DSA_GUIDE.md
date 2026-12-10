# Core data structures guide

The six classes are in `datarecall::dsa`. The examples use synthetic identifiers and assume the corresponding header has been included. Complexity bounds count node visits, comparisons, and moves. Hashing, comparing, and copying strings also costs time proportional to the bytes processed. Space bounds below count items and pointers separately from string contents.

Traversal methods return snapshots. An empty traversal returns an empty vector. Removal from an empty queue or heap returns `std::nullopt`. Methods that return a pointer use `nullptr` to indicate absence. Boolean operations report whether the request succeeded. The owning classes are noncopyable and intended for single-threaded use.

## Queue

The linked queue stores requests in first-in, first-out order. The head owns the first node, and a tail pointer gives direct access to the end. The last dequeue resets both ends. DataRecall can later use it to process scanning requests in arrival order.

- `enqueue` appends a value. Repeated values are separate entries.
- `dequeue` removes and returns the oldest value. `front` borrows it until that entry is removed or the queue is cleared or destroyed.
- `isEmpty` and `size` query the current state. `clear` releases every node.

```cpp
datarecall::dsa::Queue pending;
pending.enqueue("job-A");
pending.enqueue("job-B");
auto next = pending.dequeue();  // Contains "job-A".
```

With `n` entries, storage is **O(n)**. Enqueue, dequeue, front, size, and isEmpty take **O(1)** structural time. Clear and destruction take **O(n)** time with **O(1)** auxiliary space.

**Viva question.** How does the tail pointer make enqueue constant time, and when must it be reset?

## Doubly linked list

Each node owns its successor and points back to its predecessor. Head and tail pointers make either end accessible. DataRecall can later walk scan history in chronological or reverse chronological order. The hash table also uses this list to store locations.

- `insertBeginning` and `insertEnd` add an entry at either end.
- `search` tests whether a value is present. `remove` removes the first matching entry from the head. Duplicate values can coexist.
- `forward` and `backward` return snapshots from opposite ends. `clear` releases the nodes.

```cpp
datarecall::dsa::DoublyLinkedList history;
history.insertBeginning("scan-A");
history.insertEnd("scan-B");
auto newestFirst = history.backward();  // {"scan-B", "scan-A"}
```

With `n` entries, storage is **O(n)**. End insertion and isEmpty take **O(1)** time. Searching, removing by value, traversal, and clear take **O(n)** worst-case time. Traversal returns **O(n)** space. Removal and cleanup use **O(1)** auxiliary space.

**Viva question.** Which links must change when removing the head, tail, or a middle entry?

## Hash table

The table uses an array of buckets. Each bucket heads a chain of fingerprint entries. Distinct keys can land in one bucket, so the table checks full key equality along that chain. A key maps to a linked list of distinct locations. DataRecall can later use one fingerprint to look up all corresponding locations.

- `insert(key, location)` adds a location or creates a new key. Empty strings and exact key-location duplicates are rejected.
- `search` returns a read-only pointer to the key's location list. Its address survives rehashing and location updates. Removing the key or destroying the table invalidates it.
- `update(key, oldLocation, newLocation)` replaces an existing location and appends the replacement to the location order. A replacement already stored for that key is rejected unless it equals the original.
- `remove(key)` removes a whole key and its locations. `removeLocation(key, location)` removes a single location and drops its key if the list becomes empty.
- `contains` checks for a key. `size` counts distinct keys. `bucketCount` exposes the array size. Zero initial buckets throws `std::invalid_argument`.
- Before the next distinct-key insertion would exceed the rounded-up 75% threshold, the table doubles the bucket count and redistributes existing entries. It retains its bucket count when entries are removed.

```cpp
datarecall::dsa::HashTable index;
index.insert("fingerprint-A", "location-1");
index.insert("fingerprint-A", "location-2");
auto locations = index.search("fingerprint-A")->forward();
```

For `n` keys, `B` buckets, `L` total locations, and `k` locations for the target key, storage is **O(B + n + L)**. With well-distributed bucket indices, fingerprint lookup and contains take expected **O(1)** time, with an **O(n)** worst case. Existing-key insertion, update, and location removal take expected **O(1 + k)** time and worst-case **O(n + k)** time. Whole-key removal also takes **O(k)** time to release its location list after lookup. Creating a new key takes expected amortized **O(1)** time. A resize takes **O(B + n)** time and **O(B)** additional space. The resize threshold keeps `B` proportional to `n` at the time of growth.

The table uses `std::hash<std::string>` only to select buckets. The caller supplies the fingerprint.

**Viva questions.** How does a bucket collision differ from a duplicate key-location pair? Why must entries be redistributed when the bucket count changes?

## Graph

The graph is undirected. Each vertex has a linked adjacency list, and each logical edge adds one link at each endpoint. DataRecall can later represent explicitly registered storage locations and relationships by adding vertices and edges in memory.

- `addVertex` rejects empty and duplicate IDs. `addEdge` requires two distinct existing vertices and rejects an existing edge in either direction.
- `removeEdge` removes both adjacency links. `removeVertex` also removes its incident edges. `findVertex` checks whether an ID exists.
- `breadthFirst(start)` visits vertices by distance from the start using a FIFO work array. `depthFirst(start)` follows one branch at a time using a stack of frames that remembers which neighbor comes next.
- `breadthFirstAll` and `depthFirstAll` restart from each unvisited vertex in vertex insertion order. Both follow neighbors in edge insertion order.
- `hasCycle` checks every component. An edge to an already visited vertex indicates a cycle when that vertex is different from the current vertex's parent.

```cpp
datarecall::dsa::Graph locations;
locations.addVertex("storage-A");
locations.addVertex("storage-B");
locations.addVertex("storage-C");
locations.addEdge("storage-A", "storage-B");
auto reachable = locations.breadthFirst("storage-A");  // {"storage-A", "storage-B"}
auto all = locations.depthFirstAll();                  // Includes "storage-C".
```

For `V` vertices and `E` logical edges, storage is **O(V + E)**. Finding or inserting a vertex takes **O(V)** worst-case time by ID. Adding or removing an edge takes **O(V + degree(a) + degree(b))** worst-case time for endpoints `a` and `b`. Removing a vertex, traversing the graph, and checking for cycles take **O(V + E)** worst-case time. Traversal and cycle checks use **O(V)** auxiliary space, and traversal snapshots use **O(V)** space.

**Viva questions.** Why does an undirected DFS skip the edge to the immediate parent during cycle detection? How do the all-component traversals reach isolated vertices?

## General tree

Each node can have any number of children. First-child, last-child, and next-sibling pointers preserve the siblings' insertion order. Parent pointers let depth-first traversal return from a finished branch. An independent ownership chain lets the tree free nodes without recursing. DataRecall can later use the tree to represent a supplied folder hierarchy.

- `setRoot` sets the root once until `clear`. `addChild` requires an existing parent, a unique nonempty ID, and a nonempty name distinct from its siblings' names. The same name can occur under different parents.
- `findNode` returns a read-only node with an ID and name. Its address stays valid until clear or destruction.
- `depthFirst` returns preorder IDs, and `breadthFirst` returns level-order IDs.
- `displayHierarchy` writes names to the supplied stream with two spaces of indentation per level.

```cpp
datarecall::dsa::GeneralTree folders;
folders.setRoot("root", "Project");
folders.addChild("root", "notes", "Notes");
folders.addChild("notes", "drafts", "Drafts");
auto ids = folders.depthFirst();  // {"root", "notes", "drafts"}
```

For `n` nodes, storage is **O(n)**. Setting the root takes **O(1)** structural time. Finding a node, adding a child with uniqueness checks, traversing, and clearing take **O(n)** worst-case time. DFS takes **O(1)** auxiliary space beyond its snapshot. BFS uses **O(n)** auxiliary space and both snapshots use **O(n)** space. Display visits all nodes in **O(n)** structural time and takes additional time proportional to the output characters. In a deep chain, the indentation alone can total **O(n²)** characters.

**Viva question.** How does first-child/next-sibling represent an arbitrary number of children with a fixed number of links per node?

## Priority queue

A growable array stores a binary max-heap. Each parent outranks its children. Larger integer priorities are served first. For equal priorities, a sequence number gives precedence to the earlier insertion. DataRecall can later use it to prioritize queued work.

- `insert` adds an item at the end and moves it up until the heap property holds. Payload duplicates and negative priorities are allowed.
- `peek` borrows the highest-priority value until the next modification or destruction.
- `removeHighest` moves the last item to the root and moves it down until the heap property holds.
- `size` counts queued items. `isEmpty` checks whether any remain.

```cpp
datarecall::dsa::PriorityQueue work;
work.insert("routine-A", 1);
work.insert("urgent-A", 10);
work.insert("urgent-B", 10);
auto next = work.removeHighest();  // Contains "urgent-A".
```

With `n` active items and capacity `C`, space is **O(C)**, with `C` proportional to the peak item count. Peek, size, and isEmpty are **O(1)**. Insertion is **O(log n)** amortized and **O(n)** when capacity grows. Removal takes **O(log n)** worst-case time and **O(1)** auxiliary space. Capacity is retained between insertions and removals.

**Viva question.** Given a node at array index `i`, how do you find its parent and children? Why is removal logarithmic?

## Phase 3 integration

`FileScanner::scanNext` consumes a preauthorized root from the Queue. The GeneralTree records the observed folder hierarchy. File traversal itself uses an iterative DFS stack of filesystem iterators and guarded directory handles. The HashTable associates each successful SHA-256 fingerprint with relative locations stored in its DoublyLinkedList. Graph and PriorityQueue remain available for future features. See the [file scanner guide](FILE_SCANNER.md) for complexity and examples.

## Phase 4 BK-tree

The manually implemented BK-tree adds an index for 64-bit perceptual fingerprints. A node stores one fingerprint, its distinct locations, and distance-labeled child edges. Insertion follows the edge for the computed distance. Searching uses that distance and the triangle inequality to prune irrelevant branches. A wide threshold can still visit every node. Results are sorted so repeated queries are deterministic. The Phase 3 HashTable and DoublyLinkedList remain the exact-match index. See the [ghost copy guide](GHOST_COPY_DETECTION.md) for complexity and measured benchmarks.

## Phase 5 verification

Saved-mode searches reuse the exact HashTable and DoublyLinkedList and the visual BKTree. GeneralTree and DFS remain responsible for filesystem traversal. Each registered scope retains its own evidence. The verifier counts distinct registered directories independently of consolidated matching file locations. See the [deletion verification guide](DELETION_VERIFICATION.md) for complexity and scope semantics.

## Phase 6 observation timelines

Custom HashTables validate observation IDs and index observations by saved reference and scope. Their DoublyLinkedLists preserve chronological positions and allow reverse traversal for comparisons. The existing scanner and image indexes supply exact and visual evidence. See the [resurrection guide](RESURRECTION_DETECTION.md) for lookup and persistence complexity.

## Phase 7 persistent indexes

SQLite uses internal B-tree indexes for durable reference and scope queries. The same Phase 6 classifier consumes retrieved observations. The manually implemented scanner and snapshot timeline structures still serve their original roles. See the [database guide](DATABASE.md) for query complexity and measured storage costs.

## Phase 8 scheduling and lookup

An explicit FIFO queue schedules at most 64 scope checks. The custom hash table resolves an enrolled agent ID to its config position. The scanner still uses its general tree, DFS, hash table with linked locations, and BK-tree for visual search. SQLite indexes remote history by agent, scope and reference so historical reads do not load every record. See [Distributed Networking](DISTRIBUTED_NETWORKING.md).

## Phase 9 dashboard

A custom FIFO Queue holds explicit verification jobs. The lineage module builds a custom Graph from saved reference, scope, observation and match records, then traverses it to order the SVG nodes. Exact hashing, linked locations, DFS and perceptual indexing still run through the C++ verifier. See the [dashboard guide](DASHBOARD.md).
