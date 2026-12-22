# Source from the platform root before soong_ui, then check_theme_config
# out/soong/soong.$TARGET_PRODUCT.variables before accepting the image.
if [[ -n ${ANDROID_BUILDSPEC:-} || -n ${K4_OWNER_BRUTALIST:-} ]]; then
    echo "Unexpected inherited recovery build option" >&2
    exit 1
fi
case "$1" in
    --owner)
        export ANDROID_BUILDSPEC=bootable/recovery/recovery_ui/owner.mk
        test -f "$ANDROID_BUILDSPEC" || exit 1
        ;;
    --release) ;;
    *) echo "Use --release or --owner" >&2; exit 1 ;;
esac
readonly k4_theme_mode=$1
check_theme_config() {
    python3 - "$1" "$k4_theme_mode" <<'PY'
import json
import sys
with open(sys.argv[1]) as f:
    theme = json.load(f)["VendorVars"].get("k4_recovery", {}).get("owner_brutalist")
expected = "true" if sys.argv[2] == "--owner" else None
if theme != expected:
    sys.exit("Recovery theme option does not match requested build")
PY
}
