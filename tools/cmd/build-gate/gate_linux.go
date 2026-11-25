//go:build linux

package main

import "github.com/EchoTools/nevr-runtime/tools/internal/buildgate"

func gate(o buildgate.Options, argv []string) int {
	return buildgate.Run(buildgate.SystemHost{}, o, argv)
}
