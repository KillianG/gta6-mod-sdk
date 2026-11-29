package main

import (
	"archive/zip"
	"bytes"
	"encoding/binary"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net/url"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"time"
)

const manifestName = "vehicle.json"

var vehicleID = regexp.MustCompile(`^[a-z0-9][a-z0-9_-]{0,63}$`)

type manifest struct {
	SchemaVersion int            `json:"schema_version"`
	ID            string         `json:"id"`
	Type          string         `json:"type"`
	DisplayName   string         `json:"display_name"`
	Model         string         `json:"model"`
	Vehicle       vehicleConfig  `json:"vehicle"`
	Cameras       []cameraPreset `json:"cameras"`
}

type vehicleConfig struct {
	MassKG       float64      `json:"mass_kg"`
	WheelbaseM   float64      `json:"wheelbase_m"`
	DrivenWheels string       `json:"driven_wheels"`
	Nodes        vehicleNodes `json:"nodes"`
}

type vehicleNodes struct {
	Chassis    string `json:"chassis"`
	WheelFL    string `json:"wheel_fl"`
	WheelFR    string `json:"wheel_fr"`
	WheelRL    string `json:"wheel_rl"`
	WheelRR    string `json:"wheel_rr"`
	SeatDriver string `json:"seat_driver"`
}

type cameraPreset struct {
	ID         string  `json:"id"`
	Mode       string  `json:"mode"`
	Node       string  `json:"node,omitempty"`
	FOVDegrees float64 `json:"fov_degrees"`
	DistanceM  float64 `json:"distance_m,omitempty"`
	HeightM    float64 `json:"height_m,omitempty"`
	Pitch      float64 `json:"pitch_degrees,omitempty"`
}

type gltfDocument struct {
	Asset struct {
		Version string `json:"version"`
	} `json:"asset"`
	Nodes []struct {
		Name string `json:"name"`
	} `json:"nodes"`
	Buffers []struct {
		URI string `json:"uri"`
	} `json:"buffers"`
	Images []struct {
		URI string `json:"uri"`
	} `json:"images"`
}

func main() {
	if err := run(os.Args[1:]); err != nil {
		fmt.Fprintln(os.Stderr, "victory-content:", err)
		os.Exit(1)
	}
}

func run(args []string) error {
	if len(args) == 0 {
		return errors.New("usage: victory-content <init-vehicle|validate|build> ...")
	}
	switch args[0] {
	case "init-vehicle":
		if len(args) < 3 || len(args) > 4 {
			return errors.New("usage: victory-content init-vehicle PACKAGE_DIR VEHICLE_ID [MODEL.gltf|MODEL.glb]")
		}
		var model string
		if len(args) == 4 {
			model = args[3]
		}
		return initVehicle(args[1], args[2], model)
	case "validate":
		if len(args) != 2 {
			return errors.New("usage: victory-content validate PACKAGE_DIR")
		}
		m, files, err := validatePackage(args[1])
		if err != nil {
			return err
		}
		fmt.Printf("valid vehicle %s (%d packaged files)\n", m.ID, len(files))
		return nil
	case "build":
		flags := flag.NewFlagSet("build", flag.ContinueOnError)
		flags.SetOutput(io.Discard)
		output := flags.String("o", "", "output .vmod path")
		if err := flags.Parse(args[1:]); err != nil || flags.NArg() != 1 {
			return errors.New("usage: victory-content build [-o OUTPUT.vmod] PACKAGE_DIR")
		}
		return buildPackage(flags.Arg(0), *output)
	default:
		return fmt.Errorf("unknown command %q", args[0])
	}
}

func initVehicle(root, id, sourceModel string) error {
	if !vehicleID.MatchString(id) {
		return fmt.Errorf("invalid vehicle id %q; use lower-case letters, digits, '_' or '-'", id)
	}
	manifestPath := filepath.Join(root, manifestName)
	if _, err := os.Stat(manifestPath); err == nil {
		return fmt.Errorf("%s already exists", manifestPath)
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	modelPath := "model/vehicle.glb"
	if sourceModel != "" {
		ext := strings.ToLower(filepath.Ext(sourceModel))
		if ext != ".gltf" && ext != ".glb" {
			return errors.New("source model must be glTF 2.0 (.gltf or .glb)")
		}
		modelPath = "model/vehicle" + ext
	}
	m := manifest{
		SchemaVersion: 1,
		ID:            id,
		Type:          "vehicle",
		DisplayName:   strings.ReplaceAll(id, "_", " "),
		Model:         modelPath,
		Vehicle: vehicleConfig{
			MassKG:       1500,
			WheelbaseM:   2.7,
			DrivenWheels: "rear",
			Nodes: vehicleNodes{
				Chassis: "chassis", WheelFL: "wheel_fl", WheelFR: "wheel_fr",
				WheelRL: "wheel_rl", WheelRR: "wheel_rr", SeatDriver: "seat_driver",
			},
		},
		Cameras: []cameraPreset{
			{ID: "chase", Mode: "chase", FOVDegrees: 70, DistanceM: 7, HeightM: 2},
			{ID: "top", Mode: "top_down", FOVDegrees: 60, HeightM: 25},
			{ID: "driver", Mode: "first_person", Node: "seat_driver", FOVDegrees: 75},
		},
	}
	data, err := json.MarshalIndent(m, "", "  ")
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Join(root, "model"), 0o755); err != nil {
		return err
	}
	if err := os.WriteFile(manifestPath, append(data, '\n'), 0o644); err != nil {
		return err
	}
	if sourceModel != "" {
		if err := importModel(sourceModel, filepath.Join(root, filepath.FromSlash(modelPath))); err != nil {
			return err
		}
	}
	fmt.Printf("initialized vehicle package %s\n", root)
	if sourceModel == "" {
		fmt.Printf("place a glTF 2.0 binary at %s\n", filepath.Join(root, filepath.FromSlash(modelPath)))
	}
	return nil
}

func importModel(source, destination string) error {
	doc, _, err := readModel(source)
	if err != nil {
		return fmt.Errorf("read source model: %w", err)
	}
	if err := copyFile(source, destination); err != nil {
		return err
	}
	if strings.EqualFold(filepath.Ext(source), ".glb") {
		return nil
	}
	for _, uri := range documentURIs(doc) {
		rel, skip, err := localURI(uri)
		if err != nil {
			return err
		}
		if skip {
			continue
		}
		if err := copyFile(filepath.Join(filepath.Dir(source), rel), filepath.Join(filepath.Dir(destination), rel)); err != nil {
			return fmt.Errorf("copy model dependency %q: %w", uri, err)
		}
	}
	return nil
}

func validatePackage(root string) (manifest, []string, error) {
	var m manifest
	manifestPath := filepath.Join(root, manifestName)
	data, err := os.ReadFile(manifestPath)
	if err != nil {
		return m, nil, err
	}
	decoder := json.NewDecoder(bytes.NewReader(data))
	decoder.DisallowUnknownFields()
	if err := decoder.Decode(&m); err != nil {
		return m, nil, fmt.Errorf("decode %s: %w", manifestName, err)
	}
	if decoder.Decode(&struct{}{}) != io.EOF {
		return m, nil, fmt.Errorf("decode %s: trailing JSON value", manifestName)
	}
	var problems []string
	if m.SchemaVersion != 1 {
		problems = append(problems, "schema_version must be 1")
	}
	if !vehicleID.MatchString(m.ID) {
		problems = append(problems, "id must contain only lower-case letters, digits, '_' or '-'")
	}
	if m.Type != "vehicle" {
		problems = append(problems, "type must be vehicle")
	}
	if strings.TrimSpace(m.DisplayName) == "" {
		problems = append(problems, "display_name is required")
	}
	modelRel, err := safeRelative(m.Model)
	if err != nil {
		problems = append(problems, "model: "+err.Error())
		return m, nil, problemError(problems)
	}
	ext := strings.ToLower(filepath.Ext(modelRel))
	if ext != ".gltf" && ext != ".glb" {
		problems = append(problems, "model must be a .gltf or .glb file")
	}
	modelAbs := filepath.Join(root, modelRel)
	doc, _, modelErr := readModel(modelAbs)
	if modelErr != nil {
		problems = append(problems, "model: "+modelErr.Error())
	}
	if m.Vehicle.MassKG <= 0 {
		problems = append(problems, "vehicle.mass_kg must be positive")
	}
	if m.Vehicle.WheelbaseM <= 0 {
		problems = append(problems, "vehicle.wheelbase_m must be positive")
	}
	if m.Vehicle.DrivenWheels != "front" && m.Vehicle.DrivenWheels != "rear" && m.Vehicle.DrivenWheels != "all" {
		problems = append(problems, "vehicle.driven_wheels must be front, rear, or all")
	}
	if modelErr == nil && doc.Asset.Version != "2.0" {
		problems = append(problems, "model must declare glTF asset version 2.0")
	}
	nodeNames := make(map[string]int)
	for _, node := range doc.Nodes {
		nodeNames[node.Name]++
	}
	requiredNodes := []string{m.Vehicle.Nodes.Chassis, m.Vehicle.Nodes.WheelFL, m.Vehicle.Nodes.WheelFR, m.Vehicle.Nodes.WheelRL, m.Vehicle.Nodes.WheelRR, m.Vehicle.Nodes.SeatDriver}
	seenNodes := make(map[string]bool)
	for _, name := range requiredNodes {
		if name == "" {
			problems = append(problems, "all vehicle.nodes values are required")
			break
		}
		if seenNodes[name] {
			problems = append(problems, fmt.Sprintf("vehicle node %q is assigned more than once", name))
		}
		seenNodes[name] = true
		if modelErr == nil && nodeNames[name] != 1 {
			problems = append(problems, fmt.Sprintf("model must have exactly one node named %q", name))
		}
	}
	if len(m.Cameras) == 0 {
		problems = append(problems, "at least one camera preset is required")
	}
	cameraIDs := make(map[string]bool)
	for i, camera := range m.Cameras {
		prefix := fmt.Sprintf("cameras[%d]", i)
		if !vehicleID.MatchString(camera.ID) || cameraIDs[camera.ID] {
			problems = append(problems, prefix+".id is invalid or duplicated")
		}
		cameraIDs[camera.ID] = true
		if camera.FOVDegrees < 10 || camera.FOVDegrees > 150 {
			problems = append(problems, prefix+".fov_degrees must be between 10 and 150")
		}
		if camera.Pitch < -90 || camera.Pitch > 90 {
			problems = append(problems, prefix+".pitch_degrees must be between -90 and 90")
		}
		switch camera.Mode {
		case "chase":
			if camera.DistanceM <= 0 {
				problems = append(problems, prefix+".distance_m must be positive for chase mode")
			}
		case "top_down":
			if camera.HeightM <= 0 {
				problems = append(problems, prefix+".height_m must be positive for top_down mode")
			}
		case "first_person":
			if camera.Node == "" || (modelErr == nil && nodeNames[camera.Node] != 1) {
				problems = append(problems, prefix+".node must name a model node for first_person mode")
			}
		default:
			problems = append(problems, prefix+".mode must be chase, top_down, or first_person")
		}
	}
	files := []string{manifestName, filepath.ToSlash(modelRel)}
	if modelErr == nil {
		for _, uri := range documentURIs(doc) {
			rel, skip, uriErr := localURI(uri)
			if uriErr != nil {
				problems = append(problems, "model dependency: "+uriErr.Error())
				continue
			}
			if skip {
				continue
			}
			assetAbs := filepath.Join(filepath.Dir(modelAbs), rel)
			assetPackageRel, relErr := filepath.Rel(root, assetAbs)
			if relErr != nil || strings.HasPrefix(assetPackageRel, ".."+string(filepath.Separator)) || assetPackageRel == ".." {
				problems = append(problems, fmt.Sprintf("model dependency %q escapes the package", uri))
				continue
			}
			if info, statErr := os.Stat(assetAbs); statErr != nil || info.IsDir() {
				problems = append(problems, fmt.Sprintf("model dependency %q is missing", uri))
				continue
			}
			files = append(files, filepath.ToSlash(assetPackageRel))
		}
	}
	if len(problems) != 0 {
		return m, nil, problemError(problems)
	}
	sort.Strings(files)
	files = compact(files)
	return m, files, nil
}

func buildPackage(root, output string) error {
	m, files, err := validatePackage(root)
	if err != nil {
		return err
	}
	if output == "" {
		output = m.ID + ".vmod"
	}
	file, err := os.Create(output)
	if err != nil {
		return err
	}
	archive := zip.NewWriter(file)
	failed := false
	defer func() {
		if failed {
			_ = archive.Close()
			_ = file.Close()
			_ = os.Remove(output)
		}
	}()
	for _, name := range files {
		data, readErr := os.ReadFile(filepath.Join(root, filepath.FromSlash(name)))
		if readErr != nil {
			failed = true
			_ = archive.Close()
			_ = file.Close()
			return readErr
		}
		header := &zip.FileHeader{Name: name, Method: zip.Deflate}
		header.SetMode(0o644)
		header.SetModTime(time.Date(1980, 1, 1, 0, 0, 0, 0, time.UTC))
		entry, createErr := archive.CreateHeader(header)
		if createErr != nil {
			failed = true
			return createErr
		}
		if _, writeErr := entry.Write(data); writeErr != nil {
			failed = true
			return writeErr
		}
	}
	if err := archive.Close(); err != nil {
		failed = true
		_ = file.Close()
		return err
	}
	if err := file.Close(); err != nil {
		failed = true
		return err
	}
	fmt.Printf("built %s (%d files)\n", output, len(files))
	return nil
}

func readModel(path string) (gltfDocument, []byte, error) {
	var doc gltfDocument
	data, err := os.ReadFile(path)
	if err != nil {
		return doc, nil, err
	}
	jsonData := data
	if strings.EqualFold(filepath.Ext(path), ".glb") {
		if len(data) < 20 || string(data[:4]) != "glTF" {
			return doc, nil, errors.New("invalid GLB magic or truncated header")
		}
		if binary.LittleEndian.Uint32(data[4:8]) != 2 {
			return doc, nil, errors.New("GLB version must be 2")
		}
		if int(binary.LittleEndian.Uint32(data[8:12])) != len(data) {
			return doc, nil, errors.New("GLB declared length does not match file size")
		}
		chunkLength := int(binary.LittleEndian.Uint32(data[12:16]))
		if binary.LittleEndian.Uint32(data[16:20]) != 0x4E4F534A || chunkLength > len(data)-20 {
			return doc, nil, errors.New("GLB first chunk must be valid JSON")
		}
		jsonData = bytes.TrimRight(data[20:20+chunkLength], " \t\r\n\x00")
	}
	if err := json.Unmarshal(jsonData, &doc); err != nil {
		return doc, nil, fmt.Errorf("invalid glTF JSON: %w", err)
	}
	return doc, jsonData, nil
}

func documentURIs(doc gltfDocument) []string {
	var values []string
	for _, buffer := range doc.Buffers {
		values = append(values, buffer.URI)
	}
	for _, image := range doc.Images {
		values = append(values, image.URI)
	}
	return values
}

func localURI(value string) (string, bool, error) {
	if value == "" || strings.HasPrefix(value, "data:") {
		return "", true, nil
	}
	parsed, err := url.Parse(value)
	if err != nil || parsed.IsAbs() || parsed.Host != "" || parsed.RawQuery != "" || parsed.Fragment != "" {
		return "", false, fmt.Errorf("unsupported external URI %q", value)
	}
	decoded, err := url.PathUnescape(parsed.Path)
	if err != nil {
		return "", false, fmt.Errorf("invalid URI %q", value)
	}
	rel, err := safeRelative(decoded)
	return rel, false, err
}

func safeRelative(value string) (string, error) {
	if value == "" {
		return "", errors.New("path is required")
	}
	value = filepath.FromSlash(value)
	if filepath.IsAbs(value) || filepath.VolumeName(value) != "" {
		return "", errors.New("path must be relative")
	}
	clean := filepath.Clean(value)
	if clean == ".." || strings.HasPrefix(clean, ".."+string(filepath.Separator)) {
		return "", errors.New("path must not escape the package")
	}
	return clean, nil
}

func copyFile(source, destination string) error {
	data, err := os.ReadFile(source)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(destination), 0o755); err != nil {
		return err
	}
	return os.WriteFile(destination, data, 0o644)
}

func compact(values []string) []string {
	if len(values) == 0 {
		return values
	}
	out := values[:1]
	for _, value := range values[1:] {
		if value != out[len(out)-1] {
			out = append(out, value)
		}
	}
	return out
}

func problemError(problems []string) error {
	return errors.New("package validation failed:\n  - " + strings.Join(problems, "\n  - "))
}
