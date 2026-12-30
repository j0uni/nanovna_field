# Compile the production math and HAM adapters against a simulated board.
# The closing brace of each selected top-level function begins in column 1.
/^eterm_set\(/ { print "static void"; math = 1 }
/^static void apply_edelay_at\(int i\)$/ { math = 0 }
math { print; next }
/^cal_collect\(/ || /^cal_done\(/ { print "void"; capture = 1 }
/^static const uint8_t field_standards/ { print }
/^(static )?(bool|void|uint16_t|uint32_t|const field_record_t \*)[ ]?field_(correct_between|grid_ok|record_sum|record_ref|record_save|standard_load|standard_half|pending_clear|pending_sum|pending_save|slot_ok|center_terms|set_grid|terms_ok|select_grid|capture_band)\(/ { capture = 1 }
capture { print; if (/^}/) capture = 0 }
