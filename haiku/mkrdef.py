"""Writes the program's resources: signature, version and the vector icon from art/ablyss-package-manager.hvif.
usage: mkrdef.py <icon.hvif> <VERSION file> <out.rdef>"""
import sys
data = open(sys.argv[1], 'rb').read().hex().upper()
major, middle, minor = open(sys.argv[2]).read().strip().lstrip('v').split('.')
rows = '\n'.join('\t$"%s"' % data[i:i + 64] for i in range(0, len(data), 64))
open(sys.argv[3], 'w').write('''resource app_signature "application/x-vnd.ablyss-packagemanager";
resource app_flags B_SINGLE_LAUNCH;
resource app_version {
	major  = %s,
	middle = %s,
	minor  = %s,
	short_info = "Ablyss Package Manager",
	long_info = "Installs and updates ablyssx74's apps"
};
resource(101, "BEOS:ICON") #'VICN' array {
%s
};
''' % (major, middle, minor, rows))
