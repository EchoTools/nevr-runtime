//go:build !linux

package main

import "github.com/EchoTools/nevr-runtime/tools/internal/buildgate"

func gate(_ buildgate.Options, argv []string) int { return buildgate.RunUngated(argv) }
