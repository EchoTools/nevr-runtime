package gameharness

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
)

// The -config flag (#2875, the veil-off stock run). The launcher's --config takes a config.json, and launch-client.sh passes the
// config.yaml beside it to the game as -config-file (its own text). So the command stages the given yaml beside an empty
// config.json in a directory of its own, under <work root>/game-harness/configs, and never writes into the game's nEVR root.

const (
	stagedYAMLName = "config.yaml"
	stagedJSONName = "config.json"
	configFileMode = 0o600
	configsDirName = "configs"
)

// ConfigRecord is the configuration a run was given: the path it was read from and the sha256 of its bytes. The contents are never
// recorded, because a configuration may hold keys.
type ConfigRecord struct {
	Path   string `json:"path"`
	SHA256 string `json:"sha256"`
}

// ConfigsDir is the directory the staged configurations of the runs are made in, beside the runs.
func ConfigsDir(workRoot string) string {
	return filepath.Join(filepath.Dir(RunsDir(workRoot)), configsDirName)
}

// StageConfig copies the regular file src into dst, a new directory of the run (its parent is made when absent): dst/config.yaml
// holds the bytes, dst/config.json is empty. It returns the config.json path for the launcher's --config, and the record. It refuses
// a src that is missing or not a regular file, and a dst that already exists (another run's), so a run never writes into a
// directory it did not make.
func StageConfig(src, dst string) (string, ConfigRecord, error) {
	info, err := os.Stat(src)
	if err != nil {
		return "", ConfigRecord{}, fmt.Errorf("the config file %s: %w", src, err)
	}
	if !info.Mode().IsRegular() {
		return "", ConfigRecord{}, fmt.Errorf("the config file %s is not a regular file", src)
	}
	body, err := os.ReadFile(src)
	if err != nil {
		return "", ConfigRecord{}, fmt.Errorf("the config file %s: %w", src, err)
	}
	if err := os.MkdirAll(filepath.Dir(dst), dirMode); err != nil {
		return "", ConfigRecord{}, fmt.Errorf("the configs directory: %w", err)
	}
	if err := os.Mkdir(dst, dirMode); err != nil {
		return "", ConfigRecord{}, fmt.Errorf("the config directory %s is not new: %w", dst, err)
	}
	if err := os.WriteFile(filepath.Join(dst, stagedYAMLName), body, configFileMode); err != nil {
		return "", ConfigRecord{}, fmt.Errorf("writing %s: %w", stagedYAMLName, err)
	}
	jsonPath := filepath.Join(dst, stagedJSONName)
	if err := os.WriteFile(jsonPath, nil, configFileMode); err != nil {
		return "", ConfigRecord{}, fmt.Errorf("writing %s: %w", stagedJSONName, err)
	}
	sum := sha256.Sum256(body)
	abs, err := filepath.Abs(src)
	if err != nil {
		abs = src
	}
	return jsonPath, ConfigRecord{Path: abs, SHA256: hex.EncodeToString(sum[:])}, nil
}
