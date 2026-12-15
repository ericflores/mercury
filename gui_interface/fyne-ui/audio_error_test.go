package main

import (
	"strings"
	"testing"
)

func TestFormatAudioError(t *testing.T) {
	cases := []struct {
		raw  string
		want string
	}{
		{"", "powered on and connected"},
		{"playback: pa_stream_connect_playback: (5) No such entity", "Could not find the configured radio/audio interface"},
		{"playback: snd_pcm_open: (-2) No such file or directory", "Could not find the configured radio/audio interface"},
		{"capture: Device or resource busy", "in use by another program"},
		{"playback: pa_context_connect: Connection refused", "audio service"},
		{"capture: Permission denied", "Permission denied"},
		{"Invalid argument", "Settings -> Soundcards"},
	}
	for _, tc := range cases {
		got := formatAudioError(tc.raw)
		if !strings.Contains(got, tc.want) {
			t.Fatalf("formatAudioError(%q) = %q, want substring %q", tc.raw, got, tc.want)
		}
		if tc.raw != "" && !strings.Contains(got, tc.raw) {
			t.Fatalf("formatAudioError(%q) dropped original detail: %q", tc.raw, got)
		}
	}
}
