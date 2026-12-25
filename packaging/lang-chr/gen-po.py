#!/usr/bin/env python3
"""Build Cherokee (chr) .po catalogs from a curated key->translation table.

Keys are the exact msgid strings found in the installed German catalogs on
Ubuntu 26.04 / GNOME 50 (/tmp/ammonite-lang-chr-work/*.po, produced by
msgunfmt). A context is written as "ctx\x04msgid". Only keys that really exist
in the source catalog are emitted (missing ones are reported).
"""
import re, sys, os

SRC = sys.argv[1] if len(sys.argv) > 1 else '/tmp/ammonite-lang-chr-work'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'po')

def parse(path):
    txt = open(path, encoding='utf-8').read()
    ents = {}
    for blk in txt.split('\n\n'):
        ctx = re.search(r'^msgctxt "(.*)"$', blk, re.M)
        mid = re.search(r'^msgid "(.*)"$((?:\n".*"$)*)', blk, re.M)
        if not mid:
            continue
        s = mid.group(1) + ''.join(re.findall(r'^"(.*)"$', mid.group(2), re.M))
        if not s:
            hdr = blk
            continue
        plur = re.search(r'^msgid_plural "(.*)"$', blk, re.M)
        key = ('[' + ctx.group(1) + ']' + s) if ctx else s
        ents[key] = (ctx.group(1) if ctx else None, s, plur.group(1) if plur else None)
    return ents, hdr

# ---------- shared Cherokee vocabulary ----------
C = {
 'Settings': 'ᏗᎦᏅᏛᏍᏗ', '_Settings': '_ᏗᎦᏅᏛᏍᏗ', 'Search': 'ᎠᏲᎯ', 'Search…': 'ᎠᏲᎯ…',
 'Activities': 'ᏗᎦᎸᏫᏍᏓᏁᏗ', 'Apps': 'ᏗᎬᏩᎶᏗ', 'Applications': 'ᏗᎬᏩᎶᏗ',
 'Places': 'ᏚᏓᏂᎸᎢ', 'Home': 'ᎣᏪᏅᏒᎢ', 'Desktop': 'ᎦASCARᏂᎪᏗᏍᏗ'.replace('ASCAR',''),
 'Computer': 'ᎠᏍᏆᏂᎪᏗᏍᏗ', 'Network': 'ᎠᏏᎳᏕᏫᏒᎢ', '_Network': '_ᎠᏏᎳᏕᏫᏒᎢ',
 'Documents': 'ᎪᏪᎵ', 'Downloads': 'ᎡᎳᏗᏍᎩ', 'Music': 'ᎧᏃᎩᏍᏗ', 'Pictures': 'ᏗᏓᏟᎶᏍᏔᏅᎢ',
 'Videos': 'ᏗᏓᏴᎳᏛᏍᎩ', 'Trash': 'ᎤᏲᎢ', 'Files': 'ᎪᏪᎵ', 'File': 'ᎪᏪᎵ', '_File': '_ᎪᏪᎵ',
 'Recent': 'ᎩᎳ ᎢᎬᏱ', 'Starred': 'ᏃᏈᏏ ᎤᏩᏒ', 'Other Locations': 'ᏐᎢ ᏚᏓᏂᎸᎢ',
 'File System': 'ᎪᏪᎵ ᏄᏍᏛᎢ', 'Bluetooth': 'Bluetooth', 'Wi–Fi': 'Wi–Fi', 'Wi-Fi': 'Wi-Fi',
 'Sound': 'ᎧᏁᎬᎢ', 'Volume': 'ᎧᏃᎩᏍᎩ', 'Notifications': 'ᎠᎦᏙᏢᏍᎩ', 'Calendar': 'ᏅᏙ ᏗᏎᏍᏗ',
 'Today': 'ᎪᎯ ᎢᎦ', 'Yesterday': 'ᏒᎯ', 'Tomorrow': 'ᏌᎾᎴᎢ', 'Clear': 'ᎠᏍᎪᎸᏗᏍᏗ',
 'Yes': 'ᎥᎥ', '_Yes': '_ᎥᎥ', 'No': 'ᎥᏝ', '_No': '_ᎥᏝ', 'Cancel': 'ᎠᏲᏍᏗ', '_Cancel': '_ᎠᏲᏍᏗ',
 'Cance_l': 'ᎠᏲᏍᏗ', 'Close': 'ᏍᏚᎲᎦ', '_Close': '_ᏍᏚᎲᎦ', 'OK': 'ᎰᏩ', '_OK': '_ᎰᏩ',
 'Open': 'ᎯᏍᏚᎢᏗ', '_Open': '_ᎯᏍᏚᎢᏗ', 'Save': 'ᎡᏙᏓᏍᏗ', '_Save': '_ᎡᏙᏓᏍᏗ',
 'Apply': 'ᏩᏛᏁᏗ', '_Apply': '_ᏩᏛᏁᏗ', 'Delete': 'ᎠᏲᎲᏍᏗ', '_Delete': '_ᎠᏲᎲᏍᏗ',
 'Help': 'ᎠᏍᏕᎵᏙᎯ', '_Help': '_ᎠᏍᏕᎵᏙᎯ', 'Preferences': 'ᏗᏑᎵᏍᏗ', '_Preferences': '_ᏗᏑᎵᏍᏗ',
 'Quit': 'ᎠᏂᎩᏍᏗ', '_Quit': '_ᎠᏂᎩᏍᏗ', 'Copy': 'ᎠᏩᏛᏗᏍᎩ', '_Copy': '_ᎠᏩᏛᏗᏍᎩ',
 'Cut': 'ᎠᏍᏙᏯᏍᏗ', 'Cu_t': 'ᎠᏍᏙᏯᏍᏗ', 'Paste': 'ᎠᎧᏁᏍᏗ', '_Paste': '_ᎠᎧᏁᏍᏗ',
 'Select All': 'ᏂᎦᏛ ᎯᏑᏰᎩ', 'Select _All': 'ᏂᎦᏛ _ᎯᏑᏰᎩ', '_Select All': '_ᏂᎦᏛ ᎯᏑᏰᎩ',
 'Undo': 'ᎠᏎᏂᏍᏗ', '_Undo': '_ᎠᏎᏂᏍᏗ', 'Redo': 'ᏏᏊ ᎭᏛᏁᎵ', '_Redo': '_ᏏᏊ ᎭᏛᏁᎵ',
 'Back': 'ᎣᏂᏗᏢ', '_Back': '_ᎣᏂᏗᏢ', 'Forward': 'ᎢᎬᏱᏗᏢ', '_Forward': '_ᎢᎬᏱᏗᏢ',
 'Add': 'ᎧᏁᎢᏍᏗ', '_Add': '_ᎧᏁᎢᏍᏗ', 'Remove': 'ᎠᎲᏍᏗ', '_Remove': '_ᎠᎲᏍᏗ', '_Remove…': '_ᎠᎲᏍᏗ…',
 'Edit': 'ᎠᏓᏁᏟᏴᏍᏗ', '_Edit': '_ᎠᏓᏁᏟᏴᏍᏗ', 'New': 'ᎢᏤᎢ', '_New': '_ᎢᏤᎢ',
 'Print': 'ᏗᎪᏪᎵ ᎠᏑᏴᏗ', '_Print': '_ᏗᎪᏪᎵ ᎠᏑᏴᏗ', 'Stop': 'ᎠᎴᏫᏍᏓ', '_Stop': '_ᎠᎴᏫᏍᏓ',
 'Refresh': 'ᎢᏤ ᎢᎦᏁᎸᎯ', '_Refresh': '_ᎢᏤ ᎢᎦᏁᎸᎯ', 'Find': 'ᎠᏩᏛᎲᏍᏗ', '_Find': '_ᎠᏩᏛᎲᏍᏗ',
 'Replace': 'ᎠᏓᏁᏟᏴᏍᏗ', '_Replace': '_ᎠᏓᏁᏟᏴᏍᏗ', 'Select': 'ᎯᏑᏰᎩ', '_Select': '_ᎯᏑᏰᎩ',
 'Rename': 'ᎢᏤ ᏚᏙᎥᎢ', '_Rename': '_ᎢᏤ ᏚᏙᎥᎢ', 'Properties': 'ᎢᏳᏍᏗ', '_Properties': '_ᎢᏳᏍᏗ',
 'About': 'ᎧᏃᎮᏛ', '_About': '_ᎧᏃᎮᏛ', 'Connect': 'ᏍᏓᏯ ᎯᎬᏁᏗ', '_Connect': '_ᏍᏓᏯ ᎯᎬᏁᏗ',
 'C_onnect': 'ᏍᏓᏯ ᎯᎬᏁᏗ', 'Co_nnect': 'ᏍᏓᏯ ᎯᎬᏁᏗ', 'Disconnect': 'ᎠᏓᎴᏅᎯᏍᏗ',
 '_Disconnect': '_ᎠᏓᎴᏅᎯᏍᏗ', 'Connected': 'ᏍᏓᏯ ᎫᎧᏁᎸᎢ', 'Not connected': 'Ꮭ ᏍᏓᏯ ᎫᎧᏁᎸᎢ',
 'On': 'ᎠᏍᏚᎢᏓ', 'Off': 'ᎠᏍᏚᏩᎩᏍᏗ', 'Turn On': 'ᎯᏍᏚᎢᏓ', 'Turn Off': 'ᎭᏍᏚᏩᎩᏍᏗ',
 'Enabled': 'ᎠᏍᏚᎢᏓ', 'Disabled': 'ᎠᏍᏚᏩᎩᏍᏗ', 'Enable': 'ᎯᏍᏚᎢᏓ', 'Disable': 'ᎭᏍᏚᏩᎩᏍᏗ',
 'Active': 'ᏚᎸᏫᏍᏓᏁᎭ', 'None': 'ᎥᏝ ᎪᎱᏍᏗ', '(None)': '(ᎥᏝ ᎪᎱᏍᏗ)', 'Default': 'ᎤᏩᏒᎢᏳᏍᏗ',
 '_Default': '_ᎤᏩᏒᎢᏳᏍᏗ', 'Automatic': 'ᎤᏩᏌ ᎠᏓᏅᏖᏗ', 'Custom': 'ᎤᏩᏒ ᏄᏍᏗᏓᏍᏗ',
 'Name': 'ᏚᏙᎥᎢ', '_Name': '_ᏚᏙᎥᎢ', '_Name:': '_ᏚᏙᎥᎢ:', 'Name:': 'ᏚᏙᎥᎢ:', 'Size': 'ᎤᏔᎾ',
 'Type': 'ᎢᏳᏍᏗ', 'Type:': 'ᎢᏳᏍᏗ:', 'Modified': 'ᏄᏓᏁᏟᏴᎾ', 'Created': 'ᏄᏪᏘᏒᎾ',
 'Accessed': 'ᎠᏴᏛ ᎬᏔᏂᏓᏍᏗ', 'Owner': 'ᎤᏤᎵᎢ', 'Permissions': 'ᏗᏓᏅᏖᏗ', 'Location': 'ᏄᏩᏛᎢ',
 'Password': 'ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ', 'Password:': 'ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ:', '_Password': '_ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ',
 'Username': 'ᏗᎬᏔᏂᏙᎯ ᏚᏙᎥᎢ', '_Username': '_ᏗᎬᏔᏂᏙᎯ ᏚᏙᎥᎢ', 'Username:': 'ᏗᎬᏔᏂᏙᎯ ᏚᏙᎥᎢ:',
 'Keyboard': 'ᏗᏐᏪᎸᏍᏗ', 'Mouse': 'ᏥᏍᏕᏥ', 'Mouse & Touchpad': 'ᏥᏍᏕᏥ & ᎠᏒᏂᏙᎯ',
 'Displays': 'ᏗᎬᏂᎨᏍᏗ', 'Display': 'ᎠᎬᏂᎨᏍᏗ', 'Power': 'ᎠᎾᎦᎵᏍᎩ', 'System': 'ᏂᎦᏓ ᏄᏍᏛᎢ',
 'Users': 'ᏗᎬᏔᏂᏙᎯ', 'User': 'ᏗᎬᏔᏂᏙᎯ', 'Accessibility': 'ᎠᏴᏛ ᎬᏙᏗ', 'Language': 'ᎦᏬᏂᎯᏍᏗ',
 '_Language': '_ᎦᏬᏂᎯᏍᏗ', 'Region & Language': 'ᎢᎬᎾᏕᎾ & ᎦᏬᏂᎯᏍᏗ',
 '_Region &amp; Language': '_ᎢᎬᎾᏕᎾ &amp; ᎦᏬᏂᎯᏍᏗ', 'Formats': 'ᏄᏍᏛᎢ',
 'Date & Time': 'ᎢᎦ ᎠᎴ ᎠᏟᎢᎵᏙᎯ', 'Privacy & Security': 'ᎤᏕᎵᏓ & ᎠᎦᏎᏍᏗ',
 'Appearance': 'ᏄᏍᏗᏓᏁᎸᎢ', 'Notifications ': 'ᎠᎦᏙᏢᏍᎩ', 'Printers': 'ᏗᎪᏪᎵ ᏗᏑᏴᏍᏗ',
 'Sharing': 'ᎠᏓᏪᏯᏍᏙᏗ', 'Online Accounts': 'ᎠᏏᎳᏕᏫᏒᎢ ᏗᏍᏆᏂᎪᏙᏗ', 'Multitasking': 'ᎤᏔᏂ ᏗᎦᎸᏫᏍᏓᏁᏗ',
 'Sound Settings': 'ᎧᏁᎬᎢ ᏗᎦᏅᏛᏍᏗ', 'Sound Output': 'ᎧᏁᎬᎢ ᏄᏪᏅᏍᎩ', 'Sound Input': 'ᎧᏁᎬᎢ ᎠᏴᏛ ᎠᏓᏅᏍᎩ',
 'System Sounds': 'ᏂᎦᏓ ᏄᏍᏛᎢ ᏗᎧᏃᎩᏍᏗ', 'Power Settings': 'ᎠᎾᎦᎵᏍᎩ ᏗᎦᏅᏛᏍᏗ',
 'Power Off': 'ᎭᏍᏚᏩᎩᏍᏗ', 'Power Off…': 'ᎭᏍᏚᏩᎩᏍᏗ…', 'Power Off Menu': 'ᎠᏍᏚᏩᎩᏍᏙᏗ ᎠᏍᏆᏂᎪᏗᏍᏗ',
 'Restart': 'ᎠᏤᎢ ᎠᏂᎩᏍᏗ', 'Restart…': 'ᎠᏤᎢ ᎠᏂᎩᏍᏗ…', 'Suspend': 'ᎠᎴᏫᏍᏓ ᎯᏓ',
 'Log Out': 'ᏂᏚᎪᏢᎦ', 'Log Out…': 'ᏂᏚᎪᏢᎦ…', '_Log Out…': '_ᏂᏚᎪᏢᎦ…',
 'Lock': 'ᏍᏓᏯᏚᏗ', 'Lock Screen': 'ᏍᏓᏯᏚᏗ ᎠᎬᏂᎨᏍᏗ', 'Unlock': 'ᎯᏍᏚᎢᏗ ᏍᏓᏯᏚᏗ',
 'Screen': 'ᎠᎬᏂᎨᏍᏗ', 'Screenshot': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ', 'Screenshots': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ',
 'Night Light': 'ᏒᏃᏱ ᎠᏨᏍᏗ', '_Night Light': '_ᏒᏃᏱ ᎠᏨᏍᏗ', 'Dark Style': 'ᎤᎵᏏᎩ ᏄᏍᏛᎢ',
 'Dark': 'ᎤᎵᏏᎩ', 'Light': 'ᎤᏗᏍᎦᎸᎢ', 'Do Not Disturb': 'Ꮭ ᏱᏍᎩᏲᏍᏙᏗ',
 'World Clocks': 'ᎡᎶᎯ ᎠᏟᎢᎵᏙᎯ', 'Add World Clocks…': 'ᎡᎶᎯ ᎠᏟᎢᎵᏙᎯ ᎧᏁᎢᏍᏗ…',
 'World': 'ᎡᎶᎯ', 'Earth': 'ᎡᎶᎯ',
 'Airplane Mode': 'ᎦᏃᎯᎵᏙᎯ ᏄᏍᏛᎢ', 'Battery': 'ᎠᎾᎦᎵᏍᎩ ᎠᏍᏆᏂᎪᏗᏍᏗ', 'Brightness': 'ᎤᏗᏍᎦᎸᎢ',
 'Microphone': 'ᎧᏁᎬᎢ ᎠᏴᏛ ᎠᏓᏅᏍᎩ', 'Headphones': 'ᎠᏛᎩᏍᏗ', 'Mute': 'ᎧᏁᎬᎢ ᎭᏍᏚᏩᎩᏍᏗ',
 'Unmute': 'ᎧᏁᎬᎢ ᎯᏍᏚᎢᏓ', 'Wired': 'ᎤᏍᏗ ᎠᏍᏓᏩᏛᏍᏗ', 'Wired Connections': 'ᎤᏍᏗ ᎠᏍᏓᏩᏛᏍᏗ',
 'Background': 'ᎣᏂᏗᏢ ᎬᏙᏗ', 'Extensions': 'ᏗᎧᏁᏨᏗ', '_Extensions': '_ᏗᎧᏁᏨᏗ',
 'New Folder': 'ᎢᏤᎢ ᎠᏯᏔᏬᏗ', 'Create Folder': 'ᎠᏯᏔᏬᏗ ᏔᏲᎲᏍᏗ', 'Folder Name': 'ᎠᏯᏔᏬᏗ ᏚᏙᎥᎢ',
 'Show Hidden Files': 'ᎠᏕᎳ ᎪᏪᎵ ᏂᎨᏒᎾ ᏗᏎᏍᏗ', 'Show _Hidden Files': 'ᎠᏕᎳ ᎪᏪᎵ ᏂᎨᏒᎾ _ᏗᏎᏍᏗ',
 'Move to Trash': 'ᎤᏲᎢ ᎭᏫᏂᏏ', '_Move to Trash': '_ᎤᏲᎢ ᎭᏫᏂᏏ', 'Mo_ve to Trash': 'ᎤᏲᎢ ᎭᏫᏂᏏ',
 'Minimize': 'ᎤᏍᏗᎨᏍᏗ', 'Maximize': 'ᎡᏆᏂᎩᏍᏗ', 'Restore': 'ᏏᏊ ᎯᎬᏁᎵ', 'Resize': 'ᎠᏟᏴ ᎤᏔᎾ',
 'Move': 'ᎯᏫᏂᏏ', 'Always on Top': 'ᏂᎪᎯᎸᎢ ᎦᎸᎳᏗ', 'Always on Visible Workspace': 'ᏂᎪᎯᎸᎢ ᎠᎬᏂᎨᏍᏗ ᏗᎦᎸᏫᏍᏓᏁᏗ',
 'Warning': 'ᎠᏓᏙᎯᏍᏙᏗ', 'Error': 'ᎦᏎᎢ', 'Information': 'ᎧᏃᎮᏛ', 'Question': 'ᎠᏛᏛᎲᏍᎩ',
 'Details': 'ᎪᎯᏊ ᏄᏍᏗᏓᏁᎸᎢ', 'Show Details': 'ᎪᎯᏊ ᏄᏍᏗᏓᏁᎸᎢ ᏗᏎᏍᏗ', 'Color': 'ᏗᏑᎶᎢᏍᏗ',
 'Font': 'ᏗᎪᏪᎶᏗ', 'General': 'ᏂᎦᏓ', 'Advanced': 'ᎢᎬᏱ', 'Devices': 'ᏗᎬᏔᏂᏙᎯ ᎬᏔᏂᏛᎢ',
 'Next': 'ᎣᏂᏴᎢ', '_Next': '_ᎣᏂᏴᎢ', 'Done': 'ᎠᎵᏍᏆᏗ', '_Done': '_ᎠᎵᏍᏆᏗ', 'Skip': 'ᏗᎴᏍᎩ',
 'Loading…': 'ᎠᏲᏟᏍᏗ…', 'Searching': 'ᎠᏲᎲᏍᎬᎢ', 'No Results Found': 'Ꮭ ᎪᎱᏍᏗ ᏱᎬᏩᏛᎲᎢ',
 'No results': 'Ꮭ ᎪᎱᏍᏗ ᏱᎬᏩᏛᎲᎢ', 'No results found': 'Ꮭ ᎪᎱᏍᏗ ᏱᎬᏩᏛᎲᎢ',
 'Camera': 'ᏗᏓᏟᎶᏍᏔᏅᎢ ᎬᏔᏂᏓᏍᏗ', 'Zoom': 'ᎡᏆᏂ ᏗᏎᏍᏗ', 'Zoom In': 'ᎡᏆᏂ ᏗᏎᏍᏗ', 'Zoom Out': 'ᎤᏍᏗᎩ ᏗᏎᏍᏗ',
 'List View': 'ᏗᏎᏍᏗ ᎪᏪᎵ', 'Grid View': 'ᏗᏟᎶᏍᏔᏅ ᏗᏎᏍᏗ', 'View': 'ᎠᎪᏩᏛᏗ', 'Sort': 'ᏗᏃᏴᎯ',
 'Eject': 'ᏗᏂᏁᏍᏗ', '_Eject': '_ᏗᏂᏁᏍᏗ', 'Unmount': 'ᎠᎲᏍᏗ', '_Unmount': '_ᎠᎲᏍᏗ', 'Mount': 'ᏍᏓᏯᎭ',
 '_Mount': '_ᏍᏓᏯᎭ', 'Star': 'ᏃᏈᏏ ᎯᏩᎯ', 'Unstar': 'ᏃᏈᏏ ᎠᎲᏍᏗ', 'Extract': 'ᏗᏂᏁᏍᏗ',
 'Workspaces': 'ᏗᎦᎸᏫᏍᏓᏁᏗ', 'Window': 'ᏦᎳᏂ', 'Windows': 'ᏦᎳᏂ', 'Administrator': 'ᎤᎬᏫᏳᎯ',
 'Memory': 'ᎠᏓᏅᏖᏍᏗ', 'Processor': 'ᏗᏂᎸᏫᏍᏓᏁᎯ', 'Graphics': 'ᏗᏟᎶᏍᏔᏅᎢ',
 'Keyboard Shortcuts': 'ᏗᏐᏪᎳᏅᎯ ᏗᏑᏰᏍᏗ', 'Input Sources': 'ᏗᏐᏪᎳᏅᎯ ᏄᏍᏗᏓᏁᎸᎢ',
 'Screen Reader': 'ᎠᎬᏂᎨᏍᏗ ᏗᎪᎵᏰᏗ', 'Large Text': 'ᎡᏆ ᏗᎪᏪᎶᏗ', 'High Contrast': 'ᎤᏟ ᏧᏓᏁᏟᏴᎢ',
 'Weather': 'ᏄᎵᏍᏔᏅ', 'Overview': 'ᏂᎦᏓ ᎠᎪᏩᏛᏗ', 'VPN': 'VPN', 'Hotspot': 'ᎤᏗᏞᎩᏓ',
}

GS = dict(C)
GS.update({
 'Type to search': 'ᎯᏐᏪᎳ ᎠᏲᎯ', 'Show Apps': 'ᏗᎬᏩᎶᏗ ᏗᏎᏍᏗ', 'Show all apps': 'ᏂᎦᏛ ᏗᎬᏩᎶᏗ ᏗᏎᏍᏗ',
 'Search Results': 'ᎠᏲᎯ ᏄᏩᏛᏒᎢ', 'Try a different search': 'ᏐᎢ ᎯᏲᏏ',
 'No Notifications': 'Ꮭ ᎠᎦᏙᏢᏍᎩ', '[action]Clear all notifications': 'ᏂᎦᏛ ᎠᎦᏙᏢᏍᎩ ᎠᏍᎪᎸᏗᏍᏗ',
 '[action]Lock Screen': 'ᏍᏓᏯᏚᏗ ᎠᎬᏂᎨᏍᏗ', 'Switch User…': 'ᏗᎬᏔᏂᏙᎯ ᎯᏁᏟᏴᎾ…',
 'Log in as another user': 'ᏐᎢ ᏗᎬᏔᏂᏙᎯ ᎭᏴᎳᏛ', 'Click or press a key to unlock': 'ᎯᏍᏆᏂᏍᏙᏗ ᎠᎴ ᎯᏐᏪᎸᏍᏗ ᎯᏍᏚᎢᏗ',
 'Swipe up to unlock': 'ᎦᎸᎳᏗᏢ ᎯᏂᏴᏂ ᎯᏍᏚᎢᏗ', 'Screen Lock disabled': 'ᎠᎬᏂᎨᏍᏗ ᏍᏓᏯᏚᏗ ᎠᏍᏚᏩᎩᏍᏗ',
 'Take Screenshot': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ ᎯᎩᏍᏗ', '[window-menu]Take Screenshot': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ ᎯᎩᏍᏗ',
 'Record Screen': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏴᎳᏛᏍᎩ', 'Screen Capture': 'ᎠᎬᏂᎨᏍᏗ ᎠᏰᏌᏗ',
 'Capture': 'ᎠᏰᏌᏗ', 'Selection': 'ᏄᏑᏰᏒᎢ', 'Area Selection': 'ᎢᎬᎾᏕᎾ ᏄᏑᏰᏒᎢ',
 'Window Selection': 'ᏦᎳᏂ ᏄᏑᏰᏒᎢ', 'Screen Selection': 'ᎠᎬᏂᎨᏍᏗ ᏄᏑᏰᏒᎢ',
 'Show Pointer': 'ᎠᏎᎯᏍᏙᏗ ᏗᏎᏍᏗ', 'Previous month': 'ᎧᏬᏂ ᏏᏅᏙ', 'Next month': 'ᎣᏂᏴᎢ ᏏᏅᏙ',
 'No Events': 'Ꮭ ᏄᏍᏗᏓᏁᎸᎢ', 'Select Audio Device': 'ᎧᏁᎬᎢ ᎬᏔᏂᏛᎢ ᎯᏑᏰᎩ',
 'Wired Settings': 'ᎤᏍᏗ ᎠᏍᏓᏩᏛᏍᏗ ᏗᎦᏅᏛᏍᏗ', 'Bluetooth Settings': 'Bluetooth ᏗᎦᏅᏛᏍᏗ',
 'Turn on Bluetooth to connect to devices': 'Bluetooth ᎯᏍᏚᎢᏓ ᏍᏓᏯ ᏧᏂᎬᏁᏗ',
 'No available or connected devices': 'Ꮭ ᎬᏔᏂᏛᎢ ᏱᎬᏩᏛᎲᎢ', 'Keyboard Settings': 'ᏗᏐᏪᎸᏍᏗ ᏗᎦᏅᏛᏍᏗ',
 'Display Settings': 'ᏗᎬᏂᎨᏍᏗ ᏗᎦᏅᏛᏍᏗ', 'Mobile Broadband Settings': 'ᎠᏰᎵ ᎠᏏᎳᏕᏫᏒᎢ ᏗᎦᏅᏛᏍᏗ',
 'Accessibility Settings': 'ᎠᏴᏛ ᎬᏙᏗ ᏗᎦᏅᏛᏍᏗ', 'VPN Settings': 'VPN ᏗᎦᏅᏛᏍᏗ',
 'All Networks': 'ᏂᎦᏛ ᎠᏏᎳᏕᏫᏒᎢ', 'Network name': 'ᎠᏏᎳᏕᏫᏒᎢ ᏚᏙᎥᎢ', 'Connection failed': 'Ꮭ ᏍᏓᏯ ᏱᎬᎧᏁᎸᎢ',
 'Power Mode': 'ᎠᎾᎦᎵᏍᎩ ᏄᏍᏛᎢ', '[Power profile]Balanced': 'ᏚᏟᎶᏍᏔᏅᎢ', '[Power profile]Performance': 'ᎤᎵᏍᏔᏅᎯ',
 '[Power profile]Power Saver': 'ᎠᎾᎦᎵᏍᎩ ᎠᎦᏎᏗ', '[Power profile]Custom': 'ᎤᏩᏒ ᏄᏍᏗᏓᏍᏗ',
 '[Quick settings button title]Power Mode': 'ᎠᎾᎦᎵᏍᎩ ᏄᏍᛛᎢ'.replace('ᛛ','Ꮫ'), '[Quick settings menu header]Power Mode': 'ᎠᎾᎦᎵᏍᎩ ᏄᏍᏛᎢ',
 'Screen Keyboard': 'ᎠᎬᏂᎨᏍᏗ ᏗᏐᏪᎸᏍᏗ', 'Visual Alerts': 'ᎠᎪᏩᏛᏗ ᎠᏓᏙᎯᏍᏙᏗ', 'Auto Rotate': 'ᎤᏩᏌ ᎠᏗᏔᏲᎯᏍᏗ',
 'Caps lock is on': 'Caps lock ᎠᏍᏚᎢᏓ', 'Change Background…': 'ᎣᏂᏗᏢ ᎬᏙᏗ ᎯᏁᏟᏴᎾ…',
 'The locations to show in world clocks': 'ᎡᎶᎯ ᎠᏟᎢᎵᏙᎯ ᏧᏂᏩᏛᎢ ᏗᏎᏍᏗ',
 '[search-result]Lock Screen': 'ᏍᏓᏯᏚᏗ ᎠᎬᏂᎨᏍᏗ', '[search-result]Log Out': 'ᏂᏚᎪᏢᎦ',
 '[search-result]Power Off': 'ᎭᏍᏚᏩᎩᏍᏗ', '[search-result]Restart': 'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[search-result]Suspend': 'ᎠᎴᏫᏍᏓ ᎯᏓ', '[search-result]Switch User': 'ᏗᎬᏔᏂᏙᎯ ᎯᏁᏟᏴᎾ',
 '[search-result]Take a Screenshot': 'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ ᎯᎩᏍᏗ',
 '[title]Log Out': 'ᏂᏚᎪᏢᎦ', '[title]Power Off': 'ᎭᏍᏚᏩᎩᏍᏗ', '[title]Restart': 'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[button]Log Out': 'ᏂᏚᎪᏢᎦ', '[button]Power Off': 'ᎭᏍᏚᏩᎩᏍᏗ', '[button]Restart': 'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[System menu in the top bar]System': 'ᏂᎦᏓ ᏄᏍᏛᎢ', 'Pin to Dash': 'ᎠᏍᏓᏴᎳᏛᏗᏍᎩ ᎯᎧᏁᎢ', 'Unpin': 'ᎠᏍᏓᏴᎳᏛᏗᏍᎩ ᎠᎲᏍᏗ',
 'New Window': 'ᎢᏤᎢ ᏦᎳᏂ', 'App Details': 'ᎬᏩᎶᏗ ᎪᎯᏊ ᏄᏍᏗᏓᏁᎸᎢ', 'Show in Files': 'ᎪᏪᎵ ᎯᎪᏩᏛᏗ',
 'Force Quit': 'ᎠᏂᎩᏍᏗ ᎠᏍᏓᏩᏛᏍᏗ', 'Quit': 'ᎠᏂᎩᏍᏗ', 'Deny': 'Ꮭ', 'Allow': 'ᎥᎥ ᎭᏛᏁᏗ',
 'Authentication Required': 'ᎠᏓᏅᏖᏗ ᎤᏚᎵ', 'Password cannot be blank': 'ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ Ꮭ ᎤᏛᏌᏁᏗ',
 'Please try again': 'ᏏᏊ ᎭᏛᏁᎵ', 'Just now': 'ᏃᏊ', 'Weather Information Unavailable': 'ᏄᎵᏍᏔᏅ ᎧᏃᎮᏛ Ꮭ ᏱᎬᏩᏛᎲᎢ',
 'Unknown title': 'Ꮭ ᎬᏔᏯ', 'Unknown artist': 'Ꮭ ᎬᏔᏯ', 'Dash': 'ᎠᏍᏓᏴᎳᏛᏗᏍᎩ',
 'Open the quick settings menu': 'ᎤᏍᏗ ᏗᎦᏅᏛᏍᏗ ᎯᏍᏚᎢᏗ', 'Show the notification list': 'ᎠᎦᏙᏢᏍᎩ ᏗᏎᏍᏗ',
 'Show the overview': 'ᏂᎦᏓ ᎠᎪᏩᏛᏗ ᏗᏎᏍᏗ',
})

EXT = dict(C)
EXT.update({
 'Favorites': 'ᎠᏓᏨᏍᏗ', 'Removable devices': 'ᎠᎲᏍᏗ ᎬᏔᏂᏛᎢ', 'Open Files': 'ᎪᏪᎵ ᎯᏍᏚᎢᏗ',
 'Open System Monitor': 'ᏂᎦᏓ ᏄᏍᏛᎢ ᎠᎦᏘᏴᎯ ᎯᏍᏚᎢᏗ', 'Window List': 'ᏦᎳᏂ ᏗᏎᏍᏗ',
 'Close all': 'ᏂᎦᏛ ᏍᏚᎲᎦ', 'Minimize all': 'ᏂᎦᏛ ᎤᏍᏗᎨᏍᏗ', 'Maximize all': 'ᏂᎦᏛ ᎡᏆᏂᎩᏍᏗ',
 'Unmaximize': 'ᎡᏆᏂᎩᏍᏗ ᎠᏎᏂᏍᏗ', 'Unminimize': 'ᎤᏍᏗᎨᏍᏗ ᎠᏎᏂᏍᏗ', 'Workspace Indicator': 'ᏗᎦᎸᏫᏍᏓᏁᏗ ᎠᏎᎯᏍᏙᏗ',
 'Number of Workspaces': 'ᏗᎦᎸᏫᏍᏓᏁᏗ ᎢᏳᏓᎵ', 'Show': 'ᏗᏎᏍᏗ', 'Behavior': 'ᏄᎵᏍᏔᏅᎯ',
 'Workspace Name': 'ᏗᎦᎸᏫᏍᏓᏁᏗ ᏚᏙᎥᎢ', 'Workspace Rules': 'ᏗᎦᎸᏫᏍᏓᏁᏗ ᏗᎧᏁᎢᏍᏗ', 'Theme name': 'ᏄᏍᏛᎢ ᏚᏙᎥᎢ',
 'CPU': 'CPU', 'Swap': 'ᎠᏓᏁᏟᏴᏍᏗ ᎠᏓᏅᏖᏍᏗ', 'Download': 'ᎡᎳᏗᏍᎩ', 'Upload': 'ᎦᎸᎳᏗᏢ ᏩᏚᎵᏏ',
 'Indicator': 'ᎠᏎᎯᏍᏙᏗ', 'Previews': 'ᎢᎬᏱ ᎠᎪᏩᏛᏗ', 'System stats': 'ᏂᎦᏓ ᏄᏍᏛᎢ ᏗᏎᏍᏗ',
})

GCC = dict(C)
GCC.update({
 'Airplane Mode On': 'ᎦᏃᎯᎵᏙᎯ ᏄᏍᏛᎢ ᎠᏍᏚᎢᏓ', 'Airplane Mode is On': 'ᎦᏃᎯᎵᏙᎯ ᏄᏍᏛᎢ ᎠᏍᏚᎢᏓ',
 'Alert Sound': 'ᎠᏓᏙᎯᏍᏙᏗ ᎧᏁᎬᎢ', 'Output': 'ᏄᏪᏅᏍᎩ', 'Input': 'ᎠᏴᏛ ᎠᏓᏅᏍᎩ',
 'Accent Color': 'ᎤᏟ ᏗᏑᎶᎢᏍᏗ', 'Style': 'ᏄᏍᏛᎢ', 'Screen Lock': 'ᎠᎬᏂᎨᏍᏗ ᏍᏓᏯᏚᏗ',
 'Change Password': 'ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ ᎯᏁᏟᏴᎾ', 'Add User': 'ᏗᎬᏔᏂᏙᎯ ᎧᏁᎢᏍᏗ', '_Administrator': '_ᎤᎬᏫᏳᎯ',
 'Hardware Model': 'ᎬᏔᏂᏛᎢ ᎢᏳᏍᏗ', 'Disk Capacity': 'ᎠᏍᏆᏂᎪᏗᏍᏗ ᎠᏯᏔᏬᏗ ᎤᏔᎾ',
 'OS Name': 'ᏂᎦᏓ ᏄᏍᏛᎢ ᏚᏙᎥᎢ', 'OS Type': 'ᏂᎦᏓ ᏄᏍᏛᎢ ᎢᏳᏍᏗ', 'GNOME Version': 'GNOME ᎢᏧᎳ',
 'Windowing System': 'ᏦᎳᏂ ᏄᏍᏛᎢ', 'Charging': 'ᎠᎾᎦᎵᏍᎩ ᎠᏓᏅᏍᎬᎢ', 'Fully charged': 'ᎧᎵ ᎠᎾᎦᎵᏍᎩ',
 'Saved Networks': 'ᎦᏁᏉ ᎠᏏᎳᏕᏫᏒᎢ', 'Visible Networks': 'ᎠᎪᏩᏛᏗ ᎠᏏᎳᏕᏫᏒᎢ', 'Choose Network': 'ᎠᏏᎳᏕᏫᏒᎢ ᎯᏑᏰᎩ',
 'Proxy': 'Proxy', 'Primary Button': 'ᎢᎬᏱ ᏍᏆᏂᏍᏙᏗ', 'Scrolling': 'ᎠᏂᏴᏌᏗᏍᏗ', '_Natural': '_ᎤᏩᏒᎢᏳᏍᏗ',
 '_Touchpad': '_ᎠᏒᏂᏙᎯ', 'Typing': 'ᏗᏐᏪᎳᏅᎯ', 'Compose Key': 'Compose ᏍᏆᏂᏍᏙᏗ',
 'Alternate Characters Key': 'ᏐᎢ ᏗᎪᏪᎶᏗ ᏍᏆᏂᏍᏙᏗ', 'Special Character Entry': 'ᎤᏓᏅᏘ ᏗᎪᏪᎶᏗ ᎠᏴᏛ ᎠᏓᏅᏍᎩ',
 'Add Input Source': 'ᏗᏐᏪᎳᏅᎯ ᏄᏍᏗᏓᏁᎸᎢ ᎧᏁᎢᏍᏗ', 'Select Language': 'ᎦᏬᏂᎯᏍᏗ ᎯᏑᏰᎩ',
 'Select Time Zone': 'ᎠᏟᎢᎵᏙᎯ ᎢᎬᎾᏕᎾ ᎯᏑᏰᎩ', '_24-hour': '_24-ᏑᏟᎶᏓ', 'Power Off': 'ᎭᏍᏚᏩᎩᏍᏗ',
 'Location Services': 'ᏄᏩᏛᎢ ᏗᎦᎸᏫᏍᏓᏁᏗ', 'File History & Trash': 'ᎪᏪᎵ ᎧᏃᎮᏛ & ᎤᏲᎢ',
 'Thunderbolt': 'Thunderbolt', 'Device Security': 'ᎬᏔᏂᏛᎢ ᎠᎦᏎᏍᏗ', 'Diagnostics': 'ᎦᏎᎢ ᎠᏩᏛᎲᏍᏗ',
 '_Device Name': '_ᎬᏔᏂᏛᎢ ᏚᏙᎥᎢ', 'Wellbeing': 'ᎣᏍᏓ ᎡᏙᎯ', 'Screen Time': 'ᎠᎬᏂᎨᏍᏗ ᎠᏟᎢᎵᏙᎯ',
 '_High Contrast': '_ᎤᏟ ᏧᏓᏁᏟᏴᎢ', '_Sound Keys': '_ᎧᏁᎬᎢ ᏍᏆᏂᏍᏙᏗ', '_Repeat Keys': '_ᏏᏊ ᏍᏆᏂᏍᏙᏗ',
 '_Cursor Blinking': '_ᎠᏎᎯᏍᏙᏗ ᎠᏓᎭᏫᏍᏓᏗᏍᎩ', 'Bluetooth Turned Off': 'Bluetooth ᎠᏍᏚᏩᎩᏍᏗ',
 'App Notifications': 'ᏗᎬᏩᎶᏗ ᎠᎦᏙᏢᏍᎩ', 'Automatic Suspend': 'ᎤᏩᏌ ᎠᎴᏫᏍᏓ ᎯᏓ',
 'Automatic Screen _Blank': 'ᎤᏩᏌ ᎠᎬᏂᎨᏍᏗ _ᎤᏛᏌ', 'Automatic Screen _Lock': 'ᎤᏩᏌ ᎠᎬᏂᎨᏍᏗ _ᏍᏓᏯᏚᏗ',
 'Background': 'ᎣᏂᏗᏢ ᎬᏙᏗ', 'Change _Wallpaper': 'ᎣᏂᏗᏢ ᎬᏙᏗ ᎯᏁᏟᏴᎾ', 'Apply Changes?': 'ᏗᏁᏟᏴᏍᏗ ᏩᏛᏁᏗ?',
 'Confirm': 'ᎭᏁᎬᎢ', 'Add Printer': 'ᏗᎪᏪᎵ ᎠᏑᏴᏍᏗ ᎧᏁᎢᏍᏗ', 'Test Mouse & Touchpad': 'ᏥᏍᏕᏥ & ᎠᏒᏂᏙᎯ ᎠᎦᏛᏛᏗ',
 'Show On-Screen Help': 'ᎠᎬᏂᎨᏍᏗ ᎠᏍᏕᎵᏙᎯ ᏗᏎᏍᏗ', '_Close': '_ᏍᏚᎲᎦ', '_Help': '_ᎠᏍᏕᎵᏙᎯ',
 'Automatic _Date &amp; Time': 'ᎤᏩᏌ _ᎢᎦ &amp; ᎠᏟᎢᎵᏙᎯ', 'Automatic Time _Zone': 'ᎤᏩᏌ ᎠᏟᎢᎵᏙᎯ _ᎢᎬᎾᏕᎾ',
})

NAUT = dict(C)
NAUT.update({
 'Other': 'ᏐᎢ', 'Show _Hidden Files': 'ᎠᏕᎳ ᎪᏪᎵ ᏂᎨᏒᎾ _ᏗᏎᏍᏗ', '_Empty Trash…': '_ᎤᏲᎢ ᎠᏍᎪᎸᏗᏍᏗ…',
 'Empty Trash?': 'ᎤᏲᎢ ᎠᏍᎪᎸᏗᏍᏗ?', '_Restore From Trash': '_ᎤᏲᎢ ᏏᏊ ᎯᎬᏁᎵ',
 '_Delete Permanently': '_ᏂᎪᎯᎸᎢ ᎠᏲᎲᏍᏗ', '_Delete Permanently…': '_ᏂᎪᎯᎸᎢ ᎠᏲᎲᏍᏗ…',
 '_Delete From Trash…': '_ᎤᏲᎢ ᎠᏲᎲᏍᏗ…', 'Add to _Bookmarks': 'ᏗᎪᏪᎵ ᏗᏍᏆᏂᎪᏙᏗ _ᎧᏁᎢᏍᏗ',
 'Remove from _Bookmarks': 'ᏗᎪᏪᎵ ᏗᏍᏆᏂᎪᏙᏗ _ᎠᎲᏍᏗ', 'New Tab': 'ᎢᏤᎢ ᎠᏍᏓᏱᏓᏍᏗᏍᎩ', '_New Tab': '_ᎢᏤᎢ ᎠᏍᏓᏱᏓᏍᏗᏍᎩ',
 'New _Tab': 'ᎢᏤᎢ _ᎠᏍᏓᏱᏓᏍᏗᏍᎩ', '_Close Tab': '_ᎠᏍᏓᏱᏓᏍᏗᏍᎩ ᏍᏚᎲᎦ', 'Open in New Tab': 'ᎢᏤᎢ ᎠᏍᏓᏱᏓᏍᏗᏍᎩ ᎯᏍᏚᎢᏗ',
 'Open in New _Tab': 'ᎢᏤᎢ _ᎠᏍᏓᏱᏓᏍᏗᏍᎩ ᎯᏍᏚᎢᏗ', 'Folder is Empty': 'ᎠᏯᏔᏬᏗ ᎤᏛᏌ', 'Trash is Empty': 'ᎤᏲᎢ ᎤᏛᏌ',
 'Show Sidebar': 'ᎠᏍᏆᏂᎪᏍᏗ ᎠᏍᏓᏴᎳᏛᏗᏍᎩ ᏗᏎᏍᏗ', 'Move to…': 'ᎯᏫᏂᏏ…', 'Copy to…': 'ᎠᏩᏛᏗᏍᎩ…',
 'Extract to…': 'ᏗᏂᏁᏍᏗ…', '_Keyboard Shortcuts': '_ᏗᏐᏪᎳᏅᎯ ᏗᏑᏰᏍᏗ', '_About Files': '_ᎧᏃᎮᏛ ᎪᏪᎵ',
 '_Preferences': '_ᏗᏑᎵᏍᏗ', 'View Options': 'ᎠᎪᏩᏛᏗ ᏗᏑᏰᏍᏗ', '_Safely Remove Drive': '_ᎣᏍᏓ ᎠᎲᏍᏗ ᎬᏔᏂᏛᎢ',
 'Refresh View': 'ᎠᎪᏩᏛᏗ ᎢᏤ ᎢᎦᏁᎸᎯ', 'Enter Location': 'ᏄᏩᏛᎢ ᎯᏐᏪᎳ', 'Original Location': 'ᎢᎬᏱ ᏄᏩᏛᎢ',
 'Rename File': 'ᎪᏪᎵ ᎢᏤ ᏚᏙᎥᎢ', 'Rename Folder': 'ᎠᏯᏔᏬᏗ ᎢᏤ ᏚᏙᎥᎢ', '_Create': '_ᏔᏲᎲᏍᏗ',
 '[shortcuts dialog]Select All': 'ᏂᎦᏛ ᎯᏑᏰᎩ', '[shortcuts dialog]Invert Selection': 'ᏄᏑᏰᏒᎢ ᎯᏁᏟᏴᎾ',
 '[shortcuts dialog]Show/Hide Hidden Files': 'ᎠᏕᎳ ᎪᏪᎵ ᏗᏎᏍᏗ/ᎠᏕᎳ', '[shortcuts dialog]Open With Default App': 'ᎤᏩᏒᎢᏳᏍᏗ ᎬᏩᎶᏗ ᎯᏍᏚᎢᏗ',
})

GTK = dict(C)
GTK.update({
 '_Clear': '_ᎠᏍᎪᎸᏗᏍᏗ', '_Discard': '_ᎠᏲᏍᏗ', '_Revert': '_ᏏᏊ ᎯᎬᏁᎵ', '_Up': '_ᎦᎸᎳᏗ', '_Down': '_ᎡᎳᏗ',
 '_Left': '_ᎠᎦᏍᎦᏂ', '_Right': '_ᎠᎦᏘᏏ', '_Home': '_ᎣᏪᏅᏒᎢ', '_Top': '_ᎦᎸᎳᏗ', '_Bottom': '_ᎡᎳᏗ',
 '_Add to Bookmarks': 'ᏗᎪᏪᎵ ᏗᏍᏆᏂᎪᏙᏗ _ᎧᏁᎢᏍᏗ', '_Copy Location': '_ᏄᏩᏛᎢ ᎠᏩᏛᏗᏍᎩ', '_Visit File': 'ᎪᏪᎵ _ᎯᏩᏛᏗ',
 'Sort _Folders Before Files': '_ᏗᏯᏔᏬᏗ ᎢᎬᏱ ᎪᏪᎵ', 'Connect to _Server': 'ᏧᎾᏕᎶᏆᏍᎩ _ᏍᏓᏯ ᎯᎬᏁᏗ',
 'Pick a File': 'ᎪᏪᎵ ᎯᏑᏰᎩ', 'Pick Files': 'ᎪᏪᎵ ᎯᏑᏰᎩ', 'Select a Folder': 'ᎠᏯᏔᏬᏗ ᎯᏑᏰᎩ',
 'Select Folders': 'ᏗᏯᏔᏬᏗ ᎯᏑᏰᎩ', 'Save a File': 'ᎪᏪᎵ ᎡᏙᏓᏍᏗ', 'Save As': 'ᏐᎢ ᏚᏙᎥᎢ ᎡᏙᏓᏍᏗ',
 'Type name of new folder': 'ᎢᏤᎢ ᎠᏯᏔᏬᏗ ᏚᏙᎥᎢ ᎯᏐᏪᎳ', 'On This Computer': 'ᎯᎠ ᎠᏍᏆᏂᎪᏗᏍᏗ',
 'Caps Lock is on': 'Caps Lock ᎠᏍᏚᎢᏓ', 'Insert Emoji': 'Emoji ᎭᏁᏍᏗ', 'Insert _Emoji': '_Emoji ᎭᏁᏍᏗ',
 'Open in New _Window': 'ᎢᏤᎢ _ᏦᎳᏂ ᎯᏍᏚᎢᏗ', 'Open the trash': 'ᎤᏲᎢ ᎯᏍᏚᎢᏗ', 'Show other locations': 'ᏐᎢ ᏚᏓᏂᎸᎢ ᏗᏎᏍᏗ',
 '_Safely Remove Drive': '_ᎣᏍᏓ ᎠᎲᏍᏗ ᎬᏔᏂᏛᎢ', '_Hidden': '_ᎠᏕᎳ', '_Create': '_ᏔᏲᎲᏍᏗ',
 'Try a different search': 'ᏐᎢ ᎯᏲᏏ', 'No applications found.': 'Ꮭ ᏗᎬᏩᎶᏗ ᏱᎬᏩᏛᎲᎢ',
 'System': 'ᏂᎦᏓ ᏄᏍᏛᎢ', 'Shortcuts': 'ᏗᏐᏪᎳᏅᎯ ᏗᏑᏰᏍᏗ', 'Menu': 'ᏗᏑᏰᏍᏗ', '_Window': '_ᏦᎳᏂ',
 'Show': 'ᏗᏎᏍᏗ', 'Reset': 'ᏏᏊ ᎯᎬᏁᎵ', 'Play': 'ᏗᏂᏲᏍᏗ', 'Lock': 'ᏍᏓᏯᏚᏗ', 'Unlock': 'ᎯᏍᏚᎢᏗ ᏍᏓᏯᏚᏗ',
 'Password:': 'ᎪᏪᎳᏅᎯ ᎧᏁᎢᏍᏗ:', 'Starred files': 'ᏃᏈᏏ ᎤᏩᏒ ᎪᏪᎵ', 'Recent files': 'ᎩᎳ ᎢᎬᏱ ᎪᏪᎵ',
 'Custom…': 'ᎤᏩᏒ ᏄᏍᏗᏓᏍᏗ…', 'Customize': 'ᎤᏩᏒ ᏄᏍᏗᏓᏍᏗ', 'More': 'ᎤᏔᏂ', 'Less': 'ᎤᏍᏗᎩ',
 'Expand': 'ᎡᏆᏂᎩᏍᏗ', 'Full Volume': 'ᎧᎵ ᎧᏃᎩᏍᎩ', 'Muted': 'ᎧᏁᎬᎢ ᎠᏍᏚᏩᎩᏍᏗ',
 'Clear Entry': 'ᎪᏪᎳᏅᎯ ᎠᏍᎪᎸᏗᏍᏗ', 'Copy to clipboard': 'ᎠᏩᏛᏗᏍᎩ ᎠᏯᏔᏬᏗ', 'Close the window': 'ᏦᎳᏂ ᏍᏚᎲᎦ',
 'Minimize the window': 'ᏦᎳᏂ ᎤᏍᏗᎨᏍᏗ', 'Maximize the window': 'ᏦᎳᏂ ᎡᏆᏂᎩᏍᏗ',
})

ISO = {
 'Cherokee': 'ᏣᎳᎩ', 'English': 'ᎩᎵᏏ', 'German': 'ᎠᏂᏛᏥ', 'French': 'ᎠᏂᎦᎸᏥ', 'Spanish': 'ᎠᏂᏍᏆᏂᏱ',
 'Italian': 'ᎢᏔᎵᏂ', 'Portuguese': 'ᏉᏥᎨᏏ', 'Dutch': 'ᎠᏂᏛᏥ ᎠᏍᏓᏅᎢ', 'Russian': 'ᏲᏂᏱ', 'Chinese': 'ᏓᎶᏂᎨ',
 'Japanese': 'ᏣᏩᏂᏏ', 'Korean': 'ᎪᎵᎠ', 'Arabic': 'ᎡᎵᏈ', 'Hebrew': 'ᎠᏂᎩᎷᏏ', 'Greek': 'ᎪᎢᎩ',
 'Latin': 'ᎳᏘᏂ', 'Hindi': 'ᎯᏂᏗ', 'Polish': 'ᏉᎳᏂᏱ', 'Turkish': 'ᎬᏃ', 'Ukrainian': 'ᏳᎧᎴᏂᎢ',
 'Swedish': 'ᏍᏫᏕᏂ', 'Norwegian': 'ᏃᏪ', 'Danish': 'ᏕᏂᏍ', 'Finnish': 'ᏫᏂᏍ', 'Irish': 'ᎠᏲᎳᏂ',
 'Welsh': 'ᏪᎵᏏ', 'Scottish Gaelic': 'ᏍᎦᏗᏏ', 'Navajo': 'ᎾᏩᎰ', 'Choctaw': 'ᏣᏔ', 'Creek': 'ᎠᎫᏌ',
 'Chickasaw': 'ᏥᎧᏌ', 'Shawnee': 'ᏌᏩᏂ', 'Lakota': 'ᎳᎪᏔ', 'Inuktitut': 'ᎢᏄᎩᑐᑦ', 'Hawaiian': 'ᎭᏩᎢ',
 'American Sign Language': 'ᎠᎺᏰᏟ ᏗᏬᏂᏏᏍᏗ ᎦᏬᏂᎯᏍᏗ', 'Vietnamese': 'ᏫᎡᏘᎾᎻ', 'Persian': 'ᏇᏏᎠᏂ',
 'Czech': 'ᏤᎩ', 'Hungarian': 'ᎲᏂᎦᎵᏂ', 'Romanian': 'ᎶᎹᏂᏱ', 'Bulgarian': 'ᏊᎵᎨᎵᏯ', 'Serbian': 'ᏒᏈᏯ',
 'Croatian': 'ᎧᎶᎡᏏᏯ', 'Thai': 'ᏔᏯᎴᏂ', 'Indonesian': 'ᎢᏂᏙᏂᏏᏯ', 'Swahili': 'ᏍᏩᎯᎵ', 'Bengali': 'ᏇᏂᎦᎵ',
}

# GTK3 stock items carry msgctxt "Stock label" (or navigation/media variants)
_STOCK = {'_OK':'_ᎰᏩ','_Cancel':'_ᎠᏲᏍᏗ','_Close':'_ᏍᏚᎲᎦ','_Open':'_ᎯᏍᏚᎢᏗ','_Save':'_ᎡᏙᏓᏍᏗ',
 'Save _As':'ᏐᎢ ᏚᏙᎥᎢ _ᎡᏙᏓᏍᏗ','_Apply':'_ᏩᏛᏁᏗ','_Delete':'_ᎠᏲᎲᏍᏗ','_Yes':'_ᎥᎥ','_No':'_ᎥᏝ',
 '_Help':'_ᎠᏍᏕᎵᏙᎯ','_Preferences':'_ᏗᏑᎵᏍᏗ','_Quit':'_ᎠᏂᎩᏍᏗ','_Copy':'_ᎠᏩᏛᏗᏍᎩ','Cu_t':'_ᎠᏍᏙᏯᏍᏗ',
 '_Paste':'_ᎠᎧᏁᏍᏗ','Select _All':'_ᏂᎦᏛ ᎯᏑᏰᎩ','_Undo':'_ᎠᏎᏂᏍᏗ','_Redo':'_ᏏᏊ ᎭᏛᏁᎵ','_Add':'_ᎧᏁᎢᏍᏗ',
 '_Remove':'_ᎠᎲᏍᏗ','_Edit':'_ᎠᏓᏁᏟᏴᏍᏗ','_New':'_ᎢᏤᎢ','_Print':'_ᏗᎪᏪᎵ ᎠᏑᏴᏗ','_Stop':'_ᎠᎴᏫᏍᏓ',
 '_Refresh':'_ᎢᏤ ᎢᎦᏁᎸᎯ','_Find':'_ᎠᏩᏛᎲᏍᏗ','Find and _Replace':'_ᎠᏩᏛᎲᏍᏗ ᎠᎴ ᎠᏓᏁᏟᏴᏍᏗ',
 '_About':'_ᎧᏃᎮᏛ','_Properties':'_ᎢᏳᏍᏗ','_Clear':'_ᎠᏍᎪᎸᏗᏍᏗ','_Discard':'_ᎠᏲᏍᏗ','_Revert':'_ᏏᏊ ᎯᎬᏁᎵ',
 'C_onnect':'ᏍᏓᏯ _ᎯᎬᏁᏗ','_Disconnect':'_ᎠᏓᎴᏅᎯᏍᏗ','_Home':'_ᎣᏪᏅᏒᎢ','_Network':'_ᎠᏏᎳᏕᏫᏒᎢ',
 '_File':'_ᎪᏪᎵ','_Fullscreen':'_ᎧᎵ ᎠᎬᏂᎨᏍᏗ','_Leave Fullscreen':'_ᎧᎵ ᎠᎬᏂᎨᏍᏗ ᏂᎯᏂᎪᎢᏍᏗ',
 '_Execute':'_ᎭᏛᏁᎵ','_Select':'_ᎯᏑᏰᎩ','_Color':'_ᏗᏑᎶᎢᏍᏗ','_Font':'_ᏗᎪᏪᎶᏗ','Zoom _In':'_ᎡᏆᏂ ᏗᏎᏍᏗ',
 'Zoom _Out':'_ᎤᏍᏗᎩ ᏗᏎᏍᏗ','Print Pre_view':'ᎢᎬᏱ _ᎠᎪᏩᏛᏗ','Page Set_up':'ᎪᏪᎵ _ᏗᎦᏅᏛᏍᏗ',
 'Error':'ᎦᏎᎢ','Information':'ᎧᏃᎮᏛ','Question':'ᎠᏛᏛᎲᏍᎩ','Warning':'ᎠᏓᏙᎯᏍᏙᏗ','_Index':'_ᏗᏎᏍᏗ',
 '_Normal Size':'_ᎤᏩᏒᎢᏳᏍᏗ ᎤᏔᎾ','_Bold':'_ᎤᏟᏍᏗ','_Italic':'_ᎠᏛᏅᏍᏗ','_Underline':'_ᎡᎳᏗ ᎠᏍᏓᏩᏛᏍᏗ',
 '_Spell Check':'_ᎪᏪᎶᏗ ᎠᎦᏛᏓᏍᏗ','_Undelete':'_ᎠᏲᎲᏍᏗ ᎠᏎᏂᏍᏗ','_Convert':'_ᎯᏁᏟᏴᎾ','_Sort':'_ᏗᏃᏴᎯ'}
for _k,_v in _STOCK.items():
    GTK['[Stock label]'+_k]=_v
GTK.update({'[Stock label, navigation]_Back':'_ᎣᏂᏗᏢ','[Stock label, navigation]_Forward':'_ᎢᎬᏱᏗᏢ',
 '[Stock label, navigation]_Up':'_ᎦᎸᎳᏗ','[Stock label, navigation]_Down':'_ᎡᎳᏗ','[Stock label, navigation]_Top':'_ᎦᎸᎳᏗ',
 '[Stock label, navigation]_Bottom':'_ᎡᎳᏗ','[Stock label, navigation]_First':'_ᎢᎬᏱ','[Stock label, navigation]_Last':'_ᎣᏂᏴᎢ',
 '[Stock label, media]_Play':'_ᏗᏂᏲᏍᏗ','[Stock label, media]P_ause':'_ᎠᎴᏫᏍᏓ ᎯᏓ','[Stock label, media]_Stop':'_ᎠᎴᏫᏍᏓ',
 '[Stock label, media]_Record':'_ᎠᏰᏌᏗ','[Stock label, media]_Next':'_ᎣᏂᏴᎢ','[Stock label, media]Pre_vious':'_ᎧᏬᏂ',
 '[Stock label, media]_Forward':'_ᎢᎬᏱᏗᏢ'})
_GSCTX = {'[button]Log Out':'ᏂᏚᎪᏢᎦ','[button]Power Off':'ᎭᏍᏚᏩᎩᏍᏗ','[button]Restart':'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[title]Log Out':'ᏂᏚᎪᏢᎦ','[title]Power Off':'ᎭᏍᏚᏩᎩᏍᏗ','[title]Restart':'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[search-result]Log Out':'ᏂᏚᎪᏢᎦ','[search-result]Power Off':'ᎭᏍᏚᏩᎩᏍᏗ','[search-result]Restart':'ᎠᏤᎢ ᎠᏂᎩᏍᏗ',
 '[search-result]Suspend':'ᎠᎴᏫᏍᏓ ᎯᏓ','[search-result]Lock Screen':'ᏍᏓᏯᏚᏗ ᎠᎬᏂᎨᏍᏗ','[search-result]Switch User':'ᏗᎬᏔᏂᏙᎯ ᎯᏁᏟᏴᎾ',
 '[search-result]Take a Screenshot':'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ ᎯᎩᏍᏗ','[action]Lock Screen':'ᏍᏓᏯᏚᏗ ᎠᎬᏂᎨᏍᏗ',
 '[action]Clear all notifications':'ᏂᎦᏛ ᎠᎦᏙᏢᏍᎩ ᎠᏍᎪᎸᏗᏍᏗ','[window-menu]Take Screenshot':'ᎠᎬᏂᎨᏍᏗ ᏗᏓᏟᎶᏍᏔᏅᎢ ᎯᎩᏍᏗ',
 '[Power profile]Balanced':'ᏚᏟᎶᏍᏔᏅᎢ','[Power profile]Performance':'ᎤᎵᏍᏔᏅᎯ','[Power profile]Power Saver':'ᎠᎾᎦᎵᏍᎩ ᎠᎦᏎᏗ',
 '[Power profile]Custom':'ᎤᏩᏒ ᏄᏍᏗᏓᏍᏗ','[Quick settings button title]Power Mode':'ᎠᎾᎦᎵᏍᎩ ᏄᏍᏛᎢ',
 '[Quick settings menu header]Power Mode':'ᎠᎾᎦᎵᏍᎩ ᏄᏍᏛᎢ','[System menu in the top bar]System':'ᏂᎦᏓ ᏄᏍᏛᎢ'}
GS.update(_GSCTX)
GCC.update({'[Power profile]Balanced':'ᏚᏟᎶᏍᏔᏅᎢ','[Power profile]Performance':'ᎤᎵᏍᏔᏅᎯ','[Power profile]Power Saver':'ᎠᎾᎦᎵᏍᎩ ᎠᎦᏎᏗ'})
NAUT.update({'[Noun]Copy':'ᎠᏩᏛᏗᏍᎩ','[Role]File':'ᎪᏪᎵ','[Role]Folder':'ᎠᏯᏔᏬᏗ','[Role]Starred':'ᏃᏈᏏ ᎤᏩᏒ',
 '[Stop an ongoing operation]Stop':'ᎠᎴᏫᏍᏓ','[Sort Criterion]_A-Z':'_A-Z','[Sort Criterion]_Z-A':'_Z-A'})

DOMAINS = [
 ('gnome-shell', 'gs.po', GS), ('gnome-shell-extensions', 'ext.po', EXT),
 ('gnome-control-center-2.0', 'gcc.po', GCC), ('nautilus', 'naut.po', NAUT),
 ('gtk40', 'gtk4.po', GTK), ('gtk30', 'gtk3.po', GTK),
 ('iso_639-3', 'iso3.po', ISO), ('iso_639-2', 'iso2.po', ISO),
]

def esc(s):
    return s

os.makedirs(OUT, exist_ok=True)
for dom, src, table in DOMAINS:
    ents, hdr = parse(os.path.join(SRC, src))
    lines = ['# Cherokee (chr / ᏣᎳᎩ) translations for %s.' % dom,
             '# Ammonite language pack - curated high-visibility UI strings.',
             '# "World"/"Earth" is translated as ᎡᎶᎯ (Elohi).',
             'msgid ""', 'msgstr ""',
             '"Project-Id-Version: ammonite-lang-chr 0.1.1\\n"',
             '"Language: chr\\n"',
             '"MIME-Version: 1.0\\n"',
             '"Content-Type: text/plain; charset=UTF-8\\n"',
             '"Content-Transfer-Encoding: 8bit\\n"',
             '"Plural-Forms: nplurals=2; plural=(n != 1);\\n"', '']
    n = 0; missing = []
    for key, tr in table.items():
        if key not in ents:
            missing.append(key); continue
        ctx, mid, plur = ents[key]
        if ctx is not None:
            lines.append('msgctxt "%s"' % ctx)
        lines.append('msgid "%s"' % mid)
        if plur is not None:
            lines.append('msgid_plural "%s"' % plur)
            lines.append('msgstr[0] "%s"' % tr)
            lines.append('msgstr[1] "%s"' % tr)
        else:
            lines.append('msgstr "%s"' % tr)
        lines.append('')
        n += 1
    open(os.path.join(OUT, dom + '.po'), 'w', encoding='utf-8').write('\n'.join(lines))
    print('%-24s %4d strings; %d table keys not in source%s' % (dom, n, len(missing), (': ' + ' ¦ '.join(missing)) if missing else ''))
