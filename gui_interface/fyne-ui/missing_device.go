package main

// withMissingSelected keeps a saved sound card visible when it is not in the
// enumerated list (typically a USB codec whose radio is switched off).  Without
// it the selector fell back to the first entry, the saved choice looked erased,
// and pressing Apply would overwrite it with "default".
func withMissingSelected(items []optionItem, selected string) []optionItem {
	if selected == "" || selected == "default" {
		return items
	}
	for _, it := range items {
		if it.ID == selected {
			return items
		}
	}
	out := make([]optionItem, 0, len(items)+1)
	out = append(out, items...)
	return append(out, optionItem{ID: selected, Name: selected + " (not connected)"})
}
