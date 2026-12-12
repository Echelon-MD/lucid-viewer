#pragma once

#include "Helpers.h"
#include <map>

class CDirectoryWatcher;

// Entry in the file list, allowing sorting by different sort criteria
class CFileDesc 
{
public:
	CFileDesc(const CString & sName, const FILETIME* lastModTime, const FILETIME* creationTime, __int64 fileSize);

	// STL sort only needs this operator to order CFileDesc objects
	bool operator < (const CFileDesc& other) const;
	bool SortAscending(const CFileDesc& other) const;

	// Get and set the sorting method - the sorting method is global
	static Helpers::ESorting GetSorting() { return sm_eSorting; }
	static bool IsSortedAscending() { return sm_bSortAscending; }
	static void SetSorting(Helpers::ESorting eSorting, bool bAscending) { sm_eSorting = eSorting; sm_bSortAscending = bAscending; }

	// Full name of file
	const CString& GetName() const { return m_sName; }

	// Only use after a rename of a file, respectively changing its modification date
	void SetName(LPCTSTR sNewName);
	void SetModificationDate(const FILETIME& lastModDate);

	// File title (without path)
	LPCTSTR GetTitle() const { return m_sTitle; }

	// Gets last modification time
	const FILETIME& GetLastModTime() const { return m_lastModTime; }

	// Gets creation time
	const FILETIME& GetCreationTime() const { return m_creationTime; }

	// Gets file size in bytes
	__int64 GetFileSize() const { return m_fileSize; }

	// Values the list is sorted by. They are the values above, except for files changed by Lucid Viewer itself
	// (rating, tags, metadata): these are sorted by the values before the change and so keep their position.
	struct CSortValues {
		FILETIME LastModTime;
		__int64 FileSize;
		int Rating; // -2: use the rating of the file
	};
	const CSortValues& GetSortValues() const { return m_sortValues; }
	void SetSortValues(const CSortValues& values) { m_sortValues = values; }
	// Sort by the real values of the file again
	void ResetSortValues();
	// Sets the new date and size after the file was changed, the sort values are not changed
	void SetChangedOnDisk(const FILETIME& lastModTime, __int64 fileSize) { m_lastModTime = lastModTime; m_fileSize = fileSize; }

	// Star rating (0-5) of the Windows property System.Rating, read once
	int GetRating() const;
	void SetRating(int nRating) { m_nRating = nRating; }

	// Date the photo was taken (System.Photo.DateTaken) as FILETIME value, the modification date if the file has none. Read once.
	__int64 GetDateTaken() const;

	// Tags of the file (System.Keywords) separated by "; ", read once
	const CString& GetKeywords() const;
	void SetKeywords(LPCTSTR sKeywords) { m_sKeywords = sKeywords; m_bKeywordsRead = true; }
	// True if one of the tags is the given tag (case is ignored)
	bool HasKeyword(LPCTSTR sTag) const;

private:
	static Helpers::ESorting sm_eSorting;
	static bool sm_bSortAscending;

	CString m_sName;
	LPCTSTR m_sTitle;
	FILETIME m_lastModTime;
	FILETIME m_creationTime;
	int m_nRandomOrderNumber;
	__int64 m_fileSize;
	CSortValues m_sortValues;
	int GetSortRating() const { return (m_sortValues.Rating != -2) ? m_sortValues.Rating : GetRating(); }
	mutable int m_nRating; // -2: not read yet
	mutable __int64 m_nDateTaken; // -2: not read yet
	mutable CString m_sKeywords;
	mutable bool m_bKeywordsRead;
};


// Manages list of files to display and navigation between image files
class CFileList
{
public:
	// sInitialFile is the initial file to show with path. It can either be an image file, a directory
	// (must end with backslash in this case) or a text file containing file names to display.
	// Supported text file encodings are ANSI, Unicode or UTF-8.
	// nLevel is increased when recursively create lists for sub-folders
	CFileList(const CString & sInitialFile, CDirectoryWatcher & directoryWatcher, 
		Helpers::ESorting eInitialSorting, bool isSortedAscending, bool bWrapAroundFolder, int nLevel = 0, bool forceSorting = false);
	~CFileList();

	// Gets a list of all supported file endings, separated by semicolon
	static CString GetSupportedFileEndings();

	// Reload file list for given file, if NULL for current file
	void Reload(LPCTSTR sFileName = NULL, bool clearForwardHistory = true);

	// Tells the file list that a file has been renamed externally
	void FileHasRenamed(LPCTSTR sOldFileName, LPCTSTR sNewFileName);

	// Tells that the modification date of the current file has changed
	void ModificationTimeChanged();

	// Move to next file in list, wrap according to navigation mode. The filelist object
	// of the next item is returned (in most situation the same object)
	CFileList* Next();
	// Move to previous file in list. The filelist object of the prev item is returned.
	CFileList* Prev();
	// Move to first file in current folder (according to sort order)
	void First();
	// Move to last file in current folder (according to sort order)
	void Last();
	// Move away from current image, either forward or backward (if on last image)
	CFileList* AwayFromCurrent();
	// Filename (with path) of the current item in the list, NULL if none
	LPCTSTR Current() const;
	// File title of the current item in the list, NULL if none
	LPCTSTR CurrentFileTitle() const;
	// Current directory without file name, NULL if none
	LPCTSTR CurrentDirectory() const;
	// Modification time of current file
	const FILETIME* CurrentModificationTime() const;
	// Get the n-next file, does not change the internal state
	LPCTSTR PeekNextPrev(int nIndex, bool bForward, bool bToggle);
	// Number of files in file list (for current directory)
	int Size() const { return (int)m_fileList.size(); }
	// Index of current file in file list (zero based)
	int CurrentIndex() const;

	// Sets the sorting of the file list and resorts the list
	void SetSorting(Helpers::ESorting eSorting, bool sortAscending);
	// Gets the sorting mode
	Helpers::ESorting GetSorting() const;
	bool IsSortedAscending() const;

	// Set the directory navigation mode
	void SetNavigationMode(Helpers::ENavigationMode eMode);
	// Gets current navigation mode
	Helpers::ENavigationMode GetNavigationMode() const { return sm_eMode; }

	// Marks the current file for toggling between this file and the current file
	void MarkCurrentFile();
	// Returns if there is a file marked for toggling
	bool FileMarkedForToggle();
	// Toggle between marked and current file
	void ToggleBetweenMarkedAndCurrentFile();

	// Sets a checkpoint on the current image
	void SetCheckpoint() { m_iterCheckPoint = m_iter; }
	// Check if we are now on another image since the last checkpoint was set
	bool ChangedSinceCheckpoint() { return m_iterCheckPoint != m_iter; }

	// Returns if the current file list is based on a slide show text file
	bool IsSlideShowList() const { return m_bIsSlideShowList; }

	// Returns if the current file exists
	bool CurrentFileExists() const;

	// Returns if the file in the given path can be moved to recycle bin (e.g. not possible for memory sticks or remote drives)
	static bool DriveHasRecycleBin(LPCTSTR filePath);

	// Deletes the file (to recycle bin)
	bool DeleteFile(LPCTSTR fileNameWithPath) const;

	// Returns if the current file exists and can be opened for reading
	bool CanOpenCurrentFileForReading() const;

	// Returns the raw file list of the current folder
	std::list<CFileDesc> & GetFileList() { return m_fileList; }

	// delete the chain of CFileLists forward and backward and only leave the current node alive
	void DeleteHistory(bool onlyForward = false);

private:
	static Helpers::ENavigationMode sm_eMode;
public:
	// Only files with at least this star rating are in the list (0: all files)
	static int GetMinRating() { return sm_nMinRating; }
	static void SetMinRating(int nMinRating) { sm_nMinRating = nMinRating; }
	// Updates the cached rating of the file after it was changed
	void UpdateRating(LPCTSTR sFileName, int nRating);
	// Only files with this tag are in the list (empty: all files)
	static LPCTSTR GetTagFilter() { return sm_sTagFilter; }
	static void SetTagFilter(LPCTSTR sTag) { sm_sTagFilter = sTag; sm_sTagFilter.Trim(); }
	// Updates the cached tags of the file after they were changed
	void UpdateKeywords(LPCTSTR sFileName, LPCTSTR sKeywords);
	// Call after Lucid Viewer has written to the file (rating, tags, metadata). The file keeps its position in the list,
	// also when the list is reloaded, although its modification date has changed. Ends when the user sorts the list.
	void KeepPosition(LPCTSTR sFileName);
	// Makes the n-th file (zero based) of the list the current one, returns false if out of range
	bool GotoIndex(int nIndex);
private:
	static int sm_nMinRating;
	static CString sm_sTagFilter;

	// Files changed by Lucid Viewer that keep their position, the key is the file name with path in lower case
	struct CKeptPosition {
		FILETIME LastModTime; // only valid as long as the file has this date, i.e. was not changed by another program
		CFileDesc::CSortValues SortValues;
		int MinRating; // filters when the file was changed
		CString TagFilter;
	};
	static std::map<CString, CKeptPosition> sm_keptPositions;
	static const CKeptPosition* FindKeptPosition(const CFileDesc& file);

	bool m_bDeleteHistory;
	bool m_bIsSlideShowList;
	bool m_bWrapAroundFolder;
	int m_nLevel;
	CString m_sInitialFile;
	CString m_sDirectory;
	// filelists for several folders are chained
	CFileList* m_next;
	CFileList* m_prev;
	std::list<CFileDesc> m_fileList;
	std::list<CFileDesc>::iterator m_iter; // current position in m_fileList
	std::list<CFileDesc>::iterator m_iterStart; // start of iteration in m_fileList
	std::list<CFileDesc>::iterator m_iterCheckPoint;

	CString m_sMarkedFile;
	CString m_sMarkedFileCurrent;
	int m_nMarkedIndexShow;

	CDirectoryWatcher & m_directoryWatcher;

	void MoveIterToLast();
	void NextInFolder();
	CFileList* GotoFirstShown();
	std::list<CFileDesc>::iterator FindFile(const CString& sName);
	CFileList* FindFileRecursively (const CString& sDirectory, const CString& sFindAfter, 
		bool bSearchThisFolder, int nLevel, int nRecursion);
	CFileList* TryCreateFileList(const CString& directory, int nNewLevel);
	CFileList* WrapToNextImage();
	CFileList* WrapToPrevImage();
	// sCurrentFile stays in the list when it was changed by Lucid Viewer and does not match the filter anymore
	void FindFiles(LPCTSTR sCurrentFile = NULL);
	void VerifyFiles();
	bool IsImageFile(const CString & sEnding);
	bool TryReadingSlideShowList(const CString & sSlideShowFile);
};
