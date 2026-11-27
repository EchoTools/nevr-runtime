package treetests

// automaton finds every one of a set of byte-string patterns in a text in one pass (Aho and Corasick, "Efficient string matching:
// an aid to bibliographic search", CACM 18(6), 1975): a trie of the patterns, a failure link from each node to the longest proper
// suffix of its string that is also a node, and, for each node, the nearest node on its failure chain that ends a pattern. The
// trie's edges are in one map keyed by the node and the byte.
type automaton struct {
	edges map[uint64]int32
	fail  []int32
	link  []int32 // the nearest node on the failure chain (not the node itself) that ends a pattern, or noNode
	ends  map[int32][]int32
}

const (
	noNode   = -1
	rootNode = 0
	byteBits = 8
)

// edgeKey is the key of the edge from node by byte c.
func edgeKey(node int32, c byte) uint64 { return uint64(node)<<byteBits | uint64(c) }

// automatonBuilder collects the patterns and builds the automaton.
type automatonBuilder struct {
	edges  map[uint64]int32
	parent []int32
	char   []byte
	depth  []int32
	ends   map[int32][]int32
}

func newAutomatonBuilder() *automatonBuilder {
	return &automatonBuilder{
		edges:  map[uint64]int32{},
		parent: []int32{noNode},
		char:   []byte{0},
		depth:  []int32{0},
		ends:   map[int32][]int32{},
	}
}

// add records that pattern ends the given tag; the same pattern can carry several tags.
func (b *automatonBuilder) add(pattern string, tag int32) {
	node := int32(rootNode)
	for i := 0; i < len(pattern); i++ {
		c := pattern[i]
		next, ok := b.edges[edgeKey(node, c)]
		if !ok {
			next = int32(len(b.parent))
			b.edges[edgeKey(node, c)] = next
			b.parent = append(b.parent, node)
			b.char = append(b.char, c)
			b.depth = append(b.depth, b.depth[node]+1)
		}
		node = next
	}
	b.ends[node] = append(b.ends[node], tag)
}

// build computes the failure links and the output links, shallowest nodes first.
func (b *automatonBuilder) build() *automaton {
	n := len(b.parent)
	a := &automaton{edges: b.edges, fail: make([]int32, n), link: make([]int32, n), ends: b.ends}
	maxDepth := int32(0)
	for _, d := range b.depth {
		maxDepth = max(maxDepth, d)
	}
	byDepth := make([][]int32, maxDepth+1)
	for v := 1; v < n; v++ {
		byDepth[b.depth[v]] = append(byDepth[b.depth[v]], int32(v))
	}
	a.link[rootNode] = noNode
	for _, level := range byDepth {
		for _, v := range level {
			p, c := b.parent[v], b.char[v]
			f := int32(rootNode)
			if p != rootNode {
				f = a.fail[p]
				for {
					if w, ok := a.edges[edgeKey(f, c)]; ok {
						f = w
						break
					}
					if f == rootNode {
						break
					}
					f = a.fail[f]
				}
			}
			a.fail[v] = f
			if _, ends := a.ends[f]; ends {
				a.link[v] = f
			} else {
				a.link[v] = a.link[f]
			}
		}
	}
	return a
}

// scan calls visit with the tag of every pattern that occurs in text, once for each tag that occurs, in no particular order.
func (a *automaton) scan(text string, visit func(tag int32)) {
	seen := map[int32]bool{}
	emit := func(node int32) {
		for _, tag := range a.ends[node] {
			if !seen[tag] {
				seen[tag] = true
				visit(tag)
			}
		}
	}
	state := int32(rootNode)
	for i := 0; i < len(text); i++ {
		c := text[i]
		for {
			if next, ok := a.edges[edgeKey(state, c)]; ok {
				state = next
				break
			}
			if state == rootNode {
				break
			}
			state = a.fail[state]
		}
		emit(state)
		for l := a.link[state]; l != noNode; l = a.link[l] {
			emit(l)
		}
	}
}
