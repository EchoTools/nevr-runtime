module github.com/EchoTools/nevr-runtime/tests/system

go 1.27.4

require (
	buf.build/gen/go/echotools/nevr-api/protocolbuffers/go v1.36.12-20261114091019-822253e08894.2
	github.com/stretchr/testify v1.12.1
	google.golang.org/protobuf v1.36.12
	nhooyr.io/websocket v1.8.17
)

require go.yaml.in/yaml/v3 v3.0.6 // indirect
