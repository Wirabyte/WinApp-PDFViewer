-- What the W-PDF ribbon buttons of Word, Excel and PowerPoint do. W-PDFViewer installs this file in
-- ~/Library/Application Scripts/<Office app>/ where the macros of the W-PDF template may call it. It runs outside
-- Office's sandbox, so it can ask where to save, move the PDF there and open W-PDFViewer.
-- The words between percent signs are replaced with text in the user's language when the file is installed.
property appId : "com.wirabyte.wpdfviewer"

on wpdf(arg)
	set AppleScript's text item delimiters to "|"
	set parts to text items of arg
	set AppleScript's text item delimiters to ""
	set mode to item 1 of parts
	if mode is "temp" then
		-- the one folder the Office app can write to without asking the user
		return (POSIX path of (path to home folder)) & "Library/Containers/" & (item 2 of parts) & "/Data/tmp/WPDF-export.pdf"
	else if mode is "ppexport" then
		-- PowerPoint cannot make a PDF from its macros, only when asked from here. The request is compiled at run time, so this
		-- file also installs for Word and Excel on a Mac without PowerPoint.
		set target to item 2 of parts
		try
			do shell script ": > " & quoted form of target
		end try
		try
			run script "on run {p}
	tell application id \"com.microsoft.Powerpoint\" to save active presentation in (POSIX file p) as save as PDF
end run" with parameters {target}
		on error m
			return m
		end try
		repeat 60 times
			try
				if ((do shell script "stat -f %z " & quoted form of target) as integer) > 0 then return "ok"
			end try
			delay 0.25
		end repeat
		return "PowerPoint did not write the PDF."
	else if mode is "ping" then
		-- self-test: proves the macros compile and can reach this file
		do shell script "date > /tmp/wpdf-addin-ping.txt"
		return "ok"
	else if mode is "viewer" then
		do shell script "open -b " & appId
		return "ok"
	else if mode is "nodoc" then
		display dialog "%NODOC%" with title "W-PDFViewer" buttons {"OK"} default button 1 with icon note
		return "ok"
	else if mode is "error" then
		set detail to ""
		if (count of parts) > 1 then set detail to item 2 of parts
		try
			do shell script "echo " & quoted form of detail & " > /tmp/wpdf-addin-error.txt"
		end try
		display dialog "%FAILED%" & return & return & detail with title "W-PDFViewer" buttons {"OK"} default button 1 with icon caution
		return "ok"
	end if

	set src to item 2 of parts
	set nm to item 3 of parts
	set docFolder to ""
	if (count of parts) > 3 then set docFolder to item 4 of parts
	if nm contains "." then
		set AppleScript's text item delimiters to "."
		set bits to text items of nm
		set nm to (items 1 thru -2 of bits) as text
		set AppleScript's text item delimiters to ""
	end if

	if mode is "test" then
		-- self-test: the exported PDF is taken out of Office's folder without asking anything
		do shell script "mv -f " & quoted form of src & " /tmp/wpdf-addin-test.pdf"
		return "ok"
	end if

	if mode is "email" then
		set dest to (do shell script "mktemp -d") & "/" & nm & ".pdf"
		do shell script "mv -f " & quoted form of src & " " & quoted form of dest
		try
			-- compiled only now, so this file also installs on a Mac without Outlook
			run script "on run {p, s}
	tell application id \"com.microsoft.Outlook\"
		set m to make new outgoing message with properties {subject:s}
		make new attachment at m with properties {file:(POSIX file p)}
		open m
		activate
	end tell
end run" with parameters {dest, nm}
		on error
			tell application "Mail"
				set m to make new outgoing message with properties {subject:nm, visible:true}
				tell m to make new attachment with properties {file name:(POSIX file dest)} at after last paragraph of content
				activate
			end tell
		end try
		return "ok"
	end if

	try
		if docFolder starts with "/" then
			set f to choose file name with prompt "%PROMPT%" default name (nm & ".pdf") default location (POSIX file docFolder)
		else
			set f to choose file name with prompt "%PROMPT%" default name (nm & ".pdf")
		end if
	on error number -128
		do shell script "rm -f " & quoted form of src
		return "cancel"
	end try
	set dest to POSIX path of f
	if dest does not end with ".pdf" then set dest to dest & ".pdf"
	do shell script "mv -f " & quoted form of src & " " & quoted form of dest
	if mode is "open" then do shell script "open -b " & appId & " " & quoted form of dest
	return "ok"
end wpdf
