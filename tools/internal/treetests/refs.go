package treetests

import "strings"

// coverPytestReferences covers each tracked file that a pytest test's text names by its repository path (the references
// rule of the current map: a test covers the files it names). The other clauses of that rule (basenames, quoted directories,
// chained parts, Go packages) are not here yet.
func coverPytestReferences(root string, tracked []string, cov Coverage) error {
	for _, test := range tracked {
		id, ok := pytestID(test)
		if !ok {
			continue
		}
		text, err := readFile(root, test)
		if err != nil {
			return err
		}
		for _, file := range tracked {
			if strings.Contains(text, file) {
				cov.add(file, id)
			}
		}
	}
	return nil
}
