# Suggested university presentation

1. **Problem and scope** Explain why scoped evidence can matter after a visible deletion. Define remaining, verified absent, and unknown.
2. **Rules the tool follows** Present operator authorization, no destructive action, exact hashes versus visual candidates, and live filesystem limitations.
3. **System diagram** Show UI → REST → verifier → guarded local scanner or enrolled TLS agent → SQLite. Explain where browser input stops.
4. **Data structures** Give the hash table/repeated locations and BK-tree dry runs. Describe DFS and graph edges. Show why FIFO is used for verification work.
5. **Live demonstration** Follow the five-to-ten minute [synthetic sequence](DEMONSTRATION_GUIDE.md).
6. **Evaluation** Show the exact final CI run, archived screenshot artifact, package checksum and benchmark caveats.
7. **Limitations and conclusions** State that auth protects the connection, that observations are scoped in time, and that owner-device testing is separately documented.
8. **Questions** Use the [viva guide](VIVA_QUESTIONS.md) to rehearse a short answer for each layer.
