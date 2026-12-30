# Example plugins

Readers of files and operations for Feusz. They need nothing that Feusz does not
bring. [Writing a plugin](../../docs/plugins.md) tells how to switch one on and how to
write your own.

- In the window: **Edit > Preferences > Plugins**, **Add File…**, and tick the plugin.
  Then drop a file on the window, or choose the operation under **New** in the
  Analysis mode.
- For one run: `feusz --use-plugin plugin.py document.fsz`
- In Python: `feusz.load_plugin("plugin.py")`

What a file tells of its measurement becomes variables with their units, beside the
datasets. Import each file into a folder of its own (`$BASENAME` as the **Folder** in the
import dialog), and the Data mode compares the folders and collects their values.

## Readers

| Plugin | Files | Datasets | Variables |
|---|---|---|---|
| [Foo spectrometer](readers/foo/foo_spectrometer.py) | [`.foo`](readers/foo/ruby.foo) | The example of the manual | Temperature, sample |
| [OMNIC SPA](readers/omnic/omnic_spa.py) | [`.spa`](readers/omnic/H2O_gas.SPA) | Infrared and Raman spectra, interferograms | Title, time, conditions, history |
| [Bio-Logic EC-Lab](readers/biologic/eclab_mpt.py) | [`.mpt`](readers/biologic/ferricyanide_cv.mpt) | All columns; a folder for each cycle if wanted | Technique, scan rate, limits, electrode, electrolyte, time |
| [Ocean Optics ProcSpec](readers/ocean_optics/procspec.py) | [`.ProcSpec`](readers/ocean_optics/fluorescence.ProcSpec) | Spectrum, dark, reference and processed; transmittance and absorbance if wanted | Integration time, scans, spectrometer, time |
| [Tektronix oscilloscope](readers/tektronix/tektronix_csv.py) | [`.csv`](readers/tektronix/rc_step_response.csv) (1) | Time and channels | Scales, sample interval, model |
| [Touchstone](readers/touchstone/touchstone.py) | [`.s1p`, `.s2p`](readers/touchstone/bandpass_filter.s2p), …, `.ts` | S, Y, Z, H or G parameters as dB, magnitude or parts; noise parameters | Reference impedance, ports, comments |
| [VASP](readers/vasp/vasprun_xml.py) | [`vasprun.xml`](readers/vasp/si_vasprun.xml) | Density of states, bands along a path and where it turns | Fermi energy, band gap, total energy, cutoff, volume |
| [JSON](readers/json/json_import.py) | [`.json`](readers/json/experiment.json) | Lists, tables of objects, 2D lists; objects are folders | Single values, also with error and unit |
| [SQLite](readers/sqlite/sqlite_import.py) | [`.sqlite`, `.db`](readers/sqlite/measurements.sqlite) | A table, all tables, or a query | A table of conditions |

(1) Choose it in the Plugins tab of the import dialog. CSV files that are dropped go to
the CSV tab, as most are not of an oscilloscope.

`H2O_gas.SPA` was measured. The other files are made up, to try the plugins.

## Operations

| Plugin | Makes |
|---|---|
| [Straight baseline](operations/baseline.py) | A signal without the line through two of its points, and its area |
| [Average of decibels](operations/db_linear_average.py) | The average of two to four datasets in dB, as powers or amplitudes, with errors |
| [Categorical to numeric](operations/categorical_to_numeric.py) | A number for each different text, and how often each is there |

Several do what plugins for Veusz did; each file names the plugin and its author. They are
written anew and have no code of those.
