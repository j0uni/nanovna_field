// SPDX-License-Identifier: GPL-3.0-or-later
// Fold flasher/index.html and the scripts it loads into one file that can be
// uploaded anywhere as it is.
const fs = require('fs');
const path = require('path');

const dir = path.join(__dirname, '..', 'flasher');
let page = fs.readFileSync(path.join(dir, 'index.html'), 'utf8');
let folded = 0;
page = page.replace(/<script src="([^"]+)"><\/script>/g, (tag, name) => {
  const code = fs.readFileSync(path.join(dir, name), 'utf8');
  if (code.includes('</script')) throw new Error(name + ' cannot be inlined');
  ++folded;
  return '<script>\n' + code + '</script>';
});
if (folded !== 2 || /<script src=|<link /.test(page)) throw new Error('unexpected page structure');
process.stdout.write(page);
