# UR2PhD benchmark handoff

The large-scale measurements in the report use
[DedupBench revision `dc3e1b490dcbc46626eb267f96c78fe5ff7ce15e`](https://github.com/ryanwng/dedupbench/commit/dc3e1b490dcbc46626eb267f96c78fe5ff7ce15e)
and the eight [nominal 8 KiB configurations](../../build/config_compare_8kb).
Download the [report PDF](https://github.com/ryanwng/dedupbench/releases/download/ur2phd-repmaxcdc/evaluating-repmaxcdc-for-data-deduplication.pdf).

## Large-scale DedupBench results

The final presentation identifies the testbed as a CloudLab
[`c6525-25g` node with an AMD EPYC 7302P](https://docs.cloudlab.us/hardware.html).
The two datasets were 158 uncompressed kernel TAR archives (69,760,051,200
bytes, 65.0 GiB) and 48 Linux virtual disk images (130,030,904,320 bytes,
121.1 GiB). The original large-scale input manifests and compiler flags are
missing. An exact CloudLab rerun needs both. The four kernel archives from the
Go follow-up and the six packaged VMDKs used for the distribution figures are
separate workloads.

The [raw logs](cloudlab/) preserve the DedupBench driver output for both
workloads, with one reported rate per algorithm. The driver’s
`MB/sec` label corresponds to MiB/s. The chunk timer covers cut-point
selection, excluding reads, chunk copying, fingerprinting and dedup indexing.
Observed mean size is input bytes divided by chunk count. DER is input bytes
divided by unique chunk bytes. Reported savings exclude metadata.

To run the same preset on a new dataset, install `build-essential`,
`libssl-dev` and `libxxhash-dev` on Ubuntu. Build the cited revision and
replace `/path/to/your/dataset` with the directory containing your files.

```sh
make -C build EXTRA_COMPILER_FLAGS=-funsigned-char
make -C dedup/tests test
make -C dedup/tests sanitize
(cd build && ./dedup_script.sh -c compare_8kb /path/to/your/dataset)
```

The wrapper replaces
`build/results.txt` and its own hash-output directory each run. The unsigned
char flag makes inherited FastCDC’s byte indexing explicit. A local sanitizer
probe found an out-of-range table index with signed char. The collaborator’s
original char mode is unrecorded. Keep the measured commit and record the
compiler, flags, dataset manifest and repeat timings with new runs.

## Regenerate the plots

Install Matplotlib, then run from the repository root.

```sh
python3 artifacts/ur2phd-handoff/plot_results.py --out /tmp/ur2phd-figures
```

This redraws the report's five benchmark figures as PNG and SVG. It uses the
raw logs for throughput, DER and observed mean chunk size, and the
[exact histograms](distribution/) for both distribution figures. The
[original slide graphics](figures/) retain the three comparison charts from
slides 10–12 and the initial Go benchmark from slide 9.

## Go follow-up

The [Go artifacts](go/) contain the four uncompressed Linux 6.6 releases’
[filenames and SHA-256 checksums](go/input-sha256.txt), timing passes, RecMaxCDC
results, boundary audit and runner sources. Obtain the corresponding `.tar.xz`
archives from the [Linux kernel archive](https://cdn.kernel.org/pub/linux/kernel/v6.x/),
decompress them, and verify the `.tar` checksums before running the commands.
For throughput, check out
[`buildbarn/go-cdc` at `3a35fe2e673c1d214ba5fc32b4b79f70501bd282`](https://github.com/buildbarn/go-cdc/commit/3a35fe2e673c1d214ba5fc32b4b79f70501bd282).
Change FastCDC’s `maxSizeBytes` from `normalSizeBytes * 4` to
`normalSizeBytes * 8` as specified in the paper. Copy
`throughput-direct.go.txt` to `cmd/measure_throughput/main.go` in that
checkout and build and run using Go 1.26.5:

```sh
go build -o measure-throughput ./cmd/measure_throughput
GOMAXPROCS=1 CDC_ALGORITHM=fast ./measure-throughput linux-6.6.10{0,1,2,3}.tar
GOMAXPROCS=1 CDC_ALGORITHM=repmax CDC_REPMAX_MIN=7740 ./measure-throughput linux-6.6.10{0,1,2,3}.tar
```

The source preserves the author’s fastest-of-five timing scope with buffered
reads. The chosen RepMaxCDC minimum and FastCDC’s nominal 8 KiB target
produced observed means less than one byte apart. The published CODE corpus
and these four archives differ in versions and project coverage.

For deduplication, copy `quality-pilot.go.txt` and
`quality-gear-table.go.txt` to `main.go` and `table.go` in a scratch
directory, build with `go build -o measure-quality main.go table.go`, and
pass the same four TARs in the same order. The runner implements the paper’s
Algorithm 7, uses a 32-bit Gear table from CDCBench’s pinned
[`cdchunking-rs` revision](https://github.com/mrd0ll4r/cdchunking-rs/tree/06e9a82f7e6575b47aeefcc005ed5a3393a79ff6),
and indexes SHA-1 fingerprints across files. It checks Algorithm 7 against
Algorithm 4 on test inputs and archive prefixes.

For the full boundary check, use
[`buildbarn/go-cdc` at `944fa23619f047e3fa3cedd8c57966f0fbb7bd8a`](https://github.com/buildbarn/go-cdc/commit/944fa23619f047e3fa3cedd8c57966f0fbb7bd8a).
Copy `audit-gear-adapter.go.txt` to the checkout root as
`experiment_gear_table.go`. Place `audit-recmax.go.txt` and
`quality-gear-table.go.txt` in `cmd/audit-recmax` as `main.go` and
`table.go`. Build with `go build -o audit-recmax ./cmd/audit-recmax` and
pass the same four TARs. The adapter promotes the Gear entries into the upper
32 bits of the Go hash to preserve order and ties. The checker compares all
boundaries and EOF with a RepMaxCDC horizon spanning the entire input file.

## Chunk-length distributions

The distribution figures use the two complete TARs and six complete packaged
VMDKs [listed by checksum](distribution/inputs.json). Run the same DedupBench
configuration on each collection in its own directory. The report’s
chunk-length histogram includes each emitted chunk, including file tails.
To recover the observed histogram from the wrapper’s hash outputs:

```sh
python3 artifacts/ur2phd-handoff/collect_histogram.py --dataset linux-archives \
    --hash-dir build/hashes_compare_8kb > /tmp/linux-chunk-lengths.csv
```

Use `--dataset packaged-vmdk` for the VMDK collection after running the
wrapper on that collection. The archived histogram preserves exact counts
for all three algorithms and both simulation seeds. The
[validation directory](validation/) records the fork tests and the separate
C++ Go-oracle experiments.

The simulation uses [Algorithm 8](distribution/simulate_repmax.cpp) with
independent random priorities, (n=6,124), (h=48,992), and six passes per
seed over the same eight file lengths. The retained histogram contains the
original seeds 7 and 11. To rerun, compile the simulator with C++17 and call:

```sh
c++ -std=c++17 -O3 artifacts/ur2phd-handoff/distribution/simulate_repmax.cpp -o simulate-repmax
./simulate-repmax 6124 48992 7 6 1421946880 1422039040 310898176 358382592 290224640 551817728 322632192 647657984
./simulate-repmax 6124 48992 11 6 1421946880 1422039040 310898176 358382592 290224640 551817728 322632192 647657984
```

The standard-library random integer distribution may map the same generator
sequence differently across toolchains. The archived histogram redraws the
report exactly.
