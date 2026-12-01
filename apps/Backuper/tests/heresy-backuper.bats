#!/usr/bin/env bats
# Tests for heresy-backuper
#   Run from apps/Backuper:    bats tests


setup() {
    BIN="$BATS_TEST_DIRNAME/../heresy-backuper"
    cd "$BATS_TEST_TMPDIR"
    mkdir src dest
    echo hello > src/a.txt
    echo hello > dest/b.txt
    TODAY="$(date +%F)"
}

teardown() {
    chmod -R u+rwx "$BATS_TEST_TMPDIR"
}

days_ago() {
    date -d "$1 days ago" +%F
}

make_tree() {
    mkdir -p src/sub/deeper src/empty-dir
    seq 1 30000 > src/sub/deeper/big.txt
    : > src/empty-file
    ln -s a.txt src/link-to-a
    ln -s no-such-file src/no-such-file-link
}

@test "missing operands are rejected" {
    run "$BIN"
    [ "$status" -eq 1 ]
    [[ "$output" == *"missing operand"* ]]
}

@test "an extra operand is rejected" {
    run "$BIN" src dest extra
    [ "$status" -eq 1 ]
    [[ "$output" == *"extra operand 'extra'"* ]]
}

@test "SOURCE must be a directory" {
    run "$BIN" src/a.txt dest
    [ "$status" -eq 1 ]
    [[ "$output" == *"'src/a.txt': Not a directory"* ]]
}

@test "DEST must be a directory" {
    run "$BIN" src dest/b.txt
    [ "$status" -eq 1 ]
    [[ "$output" == *"'dest/b.txt': Not a directory"* ]]
}

@test "the extracted archive is equal to the source tree" {
    make_tree

    run "$BIN" src dest
    [ "$status" -eq 0 ]

    mkdir extracted
    tar -xf "dest/$TODAY.tar" -C extracted
    diff -r --no-dereference src extracted
}

@test "archive entities are stored with relative names" {
    run "$BIN" src dest
    [ "$status" -eq 0 ]

    run tar -tf "dest/$TODAY.tar"
    [ "$status" -eq 0 ]
    [ "$output" = "a.txt" ]
}

@test "a 9-day-old backup is fresh" {
    touch "dest/$(days_ago 9).tar"

    run "$BIN" src dest
    [ "$status" -eq 0 ]
    [ "${lines[1]}" = "the last backup is fresh: dest/$(days_ago 9).tar" ]
}

@test "a 10-day-old backup is not fresh" {
    touch "dest/$(days_ago 10).tar"

    run "$BIN" src dest
    [ "$status" -eq 0 ]
    [ -f "dest/$TODAY.tar" ]
}
