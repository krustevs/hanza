# An optional local grid, two palette indices per byte, high nibble first.
function invalid() {
    print "Expected 1-64 equal rows of 1-64 digits (0 through 4)" > "/dev/stderr"
    bad = 1
    exit 1
}
NR == 1 {
    width = length
    print "static const uint8_t sprite[] = {"
}
{
    if (NR > 64 || length != width || width > 64 || !/^[0-4]+$/)
        invalid()
    printf "    "
    for (i = 1; i <= width; i += 2)
        printf "0x%s,", substr($0 "0", i, 2)
    print ""
}
END {
    if (bad || !NR)
        exit 1
    print "};"
    print "#define SPRITE_WIDTH " width
    print "#define SPRITE_HEIGHT " NR
}
