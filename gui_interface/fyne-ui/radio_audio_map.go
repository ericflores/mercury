package main

import "strings"

// radioAudioHints returns case-insensitive substrings that identify the
// built-in USB sound card for Hamlib radio models known to embed one.
// Returns nil for radios without built-in USB audio (e.g. FT-891, KX3, G90)
// so nothing is guessed for external interfaces.
func radioAudioHints(modelName string) []string {
	upper := strings.ToUpper(modelName)
	for _, model := range usbAudioCodecModels {
		if strings.Contains(upper, model) {
			return []string{"usb audio codec", "pcm2901", "burr-brown"}
		}
	}
	return nil
}

// Confirmed Hamlib radio models with an embedded TI/Burr-Brown PCM2901
// ("USB Audio CODEC") sound card.
var usbAudioCodecModels = []string{
	"IC-705",
	"IC-7100",
	"IC-7200",
	"IC-7300",
	"IC-7410",
	"IC-7600",
	"IC-7610",
	"IC-9700",
	"FT-710",
	"FT-991",
	"FTDX10",
	"FTDX-10",
	"FTDX101",
	"FTDX-101",
	"TS-590",
	"TS-890",
}

// matchUniqueAudioDevice returns the single item matching any hint (checked
// against both ID and Name) if and only if exactly one enumerated device
// matches.  Skip already-configured selections and "(not connected)" entries.
func matchUniqueAudioDevice(items []optionItem, hints []string) (optionItem, bool) {
	if len(hints) == 0 {
		return optionItem{}, false
	}
	var matched optionItem
	hits := 0
	for _, it := range items {
		if strings.HasSuffix(it.Name, " (not connected)") {
			continue
		}
		haystackName := strings.ToLower(it.Name)
		haystackID := strings.ToLower(it.ID)
		found := false
		for _, h := range hints {
			if strings.Contains(haystackName, h) || strings.Contains(haystackID, h) {
				found = true
				break
			}
		}
		if found {
			if hits == 0 {
				matched = it
			}
			hits++
		}
	}
	if hits != 1 {
		return optionItem{}, false
	}
	return matched, true
}

// autoSelectAudioForRadio returns suggested capture and playback device IDs
// when a built-in USB-audio radio is chosen and the current selection is still
// unset/default.  Existing explicit selections are never overridden.
func autoSelectAudioForRadio(modelName, curCapture, curPlayback string,
	captureItems, playbackItems []optionItem) (newCapture, newPlayback string, changed bool) {
	hints := radioAudioHints(modelName)
	if len(hints) == 0 {
		return curCapture, curPlayback, false
	}
	newCapture = curCapture
	newPlayback = curPlayback
	if curCapture == "" || curCapture == "default" {
		if m, ok := matchUniqueAudioDevice(captureItems, hints); ok {
			newCapture = m.ID
			changed = true
		}
	}
	if curPlayback == "" || curPlayback == "default" {
		if m, ok := matchUniqueAudioDevice(playbackItems, hints); ok {
			newPlayback = m.ID
			changed = true
		}
	}
	return newCapture, newPlayback, changed
}
