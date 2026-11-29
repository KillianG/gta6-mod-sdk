package main

import (
	"archive/zip"
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

func TestValidateAndBuildPackage(t *testing.T) {
	root := t.TempDir()
	if err := initVehicle(root, "test_car", ""); err != nil {
		t.Fatal(err)
	}
	doc := map[string]any{
		"asset": map[string]any{"version": "2.0"},
		"nodes": []map[string]string{
			{"name": "chassis"}, {"name": "wheel_fl"}, {"name": "wheel_fr"},
			{"name": "wheel_rl"}, {"name": "wheel_rr"}, {"name": "seat_driver"},
		},
	}
	data, err := json.Marshal(doc)
	if err != nil {
		t.Fatal(err)
	}
	model := filepath.Join(root, "model", "vehicle.gltf")
	if err := os.WriteFile(model, data, 0o644); err != nil {
		t.Fatal(err)
	}
	manifestPath := filepath.Join(root, manifestName)
	manifestData, err := os.ReadFile(manifestPath)
	if err != nil {
		t.Fatal(err)
	}
	var m manifest
	if err := json.Unmarshal(manifestData, &m); err != nil {
		t.Fatal(err)
	}
	m.Model = "model/vehicle.gltf"
	manifestData, err = json.MarshalIndent(m, "", "  ")
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(manifestPath, manifestData, 0o644); err != nil {
		t.Fatal(err)
	}
	if _, files, err := validatePackage(root); err != nil {
		t.Fatal(err)
	} else if len(files) != 2 {
		t.Fatalf("got %d files, want 2", len(files))
	}
	output := filepath.Join(t.TempDir(), "test_car.vmod")
	if err := buildPackage(root, output); err != nil {
		t.Fatal(err)
	}
	archive, err := zip.OpenReader(output)
	if err != nil {
		t.Fatal(err)
	}
	defer archive.Close()
	if len(archive.File) != 2 || archive.File[0].Name != "model/vehicle.gltf" || archive.File[1].Name != manifestName {
		t.Fatalf("unexpected archive entries: %#v", archive.File)
	}
}

func TestValidationRejectsMissingNode(t *testing.T) {
	root := t.TempDir()
	if err := initVehicle(root, "test_car", ""); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(root, "model", "vehicle.glb"), []byte("not a glb"), 0o644); err != nil {
		t.Fatal(err)
	}
	if _, _, err := validatePackage(root); err == nil {
		t.Fatal("expected invalid GLB to fail validation")
	}
}

func TestSafeRelativeRejectsEscape(t *testing.T) {
	if _, err := safeRelative("../outside.bin"); err == nil {
		t.Fatal("expected escaping path to fail")
	}
}
