#include <filesystem>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <openssl/sha.h>
#include<algorithm>
#include <zlib.h>
#include <vector>
#include <chrono>
#include <ctime>

using namespace std;
using namespace filesystem;

string compSHA1(const string& text) {
    unsigned char hash[SHA_DIGEST_LENGTH];
    SHA1(reinterpret_cast<const unsigned char*>(text.c_str()), text.size(), hash);

    stringstream ss;
    for (int i = 0; i < SHA_DIGEST_LENGTH; ++i) {
        ss << hex << setw(2) << setfill('0') << static_cast<int>(hash[i]);
    }
    return ss.str();
}

string rfile(const string& fname) {
    ifstream file(fname, ios::binary);
    if (!file.is_open()) {
        cout << "Error: Failed to open file: " << fname << "\n";
        return "";
    }
    stringstream buff;
    buff << file.rdbuf();
    return buff.str();
}

string compdata(const string& text) {
    uLongf compsize = compressBound(text.size());
    char* comprdata = new char[compsize];

    if (compress(reinterpret_cast<Bytef*>(comprdata), &compsize, 
                 reinterpret_cast<const Bytef*>(text.c_str()), text.size()) != Z_OK) {
        delete[] comprdata;
        cout << "Error: Data compression failed.\n";
        return "";
    }

    string compressedstr(comprdata, compsize);
    delete[] comprdata;
    return compressedstr;
}

string decompdata(const string& comprdata) {
    uLongf decompsize = comprdata.size() * 10; // Estimate decompressed size
    char* decompresseddata = new char[decompsize];

    if (uncompress(reinterpret_cast<Bytef*>(decompresseddata), &decompsize, 
                   reinterpret_cast<const Bytef*>(comprdata.c_str()), comprdata.size()) != Z_OK) {
        delete[] decompresseddata;
        cout << "Error: Data decompression failed.\n";
        return "";
    }

    string decompressedstr(decompresseddata, decompsize);
    delete[] decompresseddata;
    return decompressedstr;
}

void initializerepo() {
    if (!exists(".mygit")) {
        create_directory(".mygit");
        cout << "Created a repo .mygit\n";
    } else {
        cout << "Repo already exists\n";
        return;
    }

    create_directories(".mygit/objects");
    create_directories(".mygit/refs/heads");

    ofstream headfile(".mygit/HEAD");
    if (headfile.is_open()) {
        headfile << "ref: refs/heads/master";
        headfile.close();
        cout << "HEAD initialized to refs/heads/master\n";
    } else {
        cout << "ERROR: Could not create HEAD file.\n";
    }
}

void writeblobfunc(const string& sha1, const string& text) {
    string dpath = ".mygit/objects/" + sha1.substr(0, 2);
    string fpath = dpath + "/" + sha1.substr(2);

    create_directories(dpath);

    string comprdata = compdata(text);
    if (comprdata.empty()) {
        cout << "Error: Failed to compress text.\n";
        return;
    }

    ofstream blobfile(fpath, ios::binary);
    if (blobfile.is_open()) {
        blobfile.write(comprdata.c_str(), comprdata.size());
        blobfile.close();
        cout << "Stored object at: .mygit/objects/" << sha1.substr(0, 2) << "/" << sha1.substr(2) << "\n";
    } else {
        cout << "Error: Failed to write object.\n";
    }
}

void hashobjfunc(int argc, char* argv[]) {
    if (argc < 3) {
        cout << "Correct command: ./mygit hash-object [-w] <filename>\n";
        return;
    }

    bool writing = false;
    string fname;
    string objtype = "txt";

    if (string(argv[2]) == "-w") {
        writing = true;
        if (argc < 4) {
            cout << "Correct command: ./mygit hash-object [-w] <filename>\n";
            return;
        }
        fname = argv[3];
        objtype = "blob";
    } else {
        fname = argv[2];
    }

    string data = rfile(fname);
    if (data.empty()) {
        return;
    }

    string header = objtype + " " + to_string(data.size()) + '\0';
    string totContent = header + data;

    string sha1 = compSHA1(totContent);
    cout << "SHA-1 Hash of data in file: " << sha1 << "\n";

    if (writing) {
        writeblobfunc(sha1, totContent);
    }
}

void catfilefunc(int argc, char* argv[]) {
    if (argc < 4) {
        cout << "Correct command: ./mygit cat-file <flag> <file_sha>\n";
        return;
    }

    string flag = argv[2];
    string sha1 = argv[3];

    string dpath = ".mygit/objects/" + sha1.substr(0, 2);
    string fpath = dpath + "/" + sha1.substr(2);

    if (!exists(fpath)) {
        cout << "Error: Object not found.\n";
        return;
    }

    string compContent = rfile(fpath);
    if (compContent.empty()) {
        cout << "Error: Could not read compressed object data.\n";
        return;
    }

    string totContent = decompdata(compContent);
    if (totContent.empty()) {
        cout << "Error: Decompression failed.\n";
        return;
    }

    size_t headerEnd = totContent.find('\0');
    if (headerEnd == string::npos) {
        cout << "Error: Invalid object format.\n";
        return;
    }

    string header = totContent.substr(0, headerEnd);
    string data = totContent.substr(headerEnd + 1);

    stringstream ss(header);
    string objtype;
    size_t objsize;
    ss >> objtype >> objsize;

    if (flag == "-p") {
        cout << "Data in " << objtype<<"file" << ":\n" << data << "\n";
    } else if (flag == "-s") {
        cout << "Size: " << objsize << " bytes\n";
    } else if (flag == "-t") {
        cout << "Type: " << objtype << "\n";
    } else {
        cout << "Unknown flag: " << flag << "\n";
    }
}

string writetreefunc(const string& directory = ".") {
    stringstream treedata;

    for (const auto& ent : directory_iterator(directory)) {
        if (ent.path().string().find(".mygit") != string::npos) {
            continue;
        }

        if (ent.is_directory()) {
            string subTreeSha1 = writetreefunc(ent.path().string());
            string dirName = ent.path().filename().string();
            treedata << "040000 " << subTreeSha1 << " " << dirName << "\n";
        } else {
            string filepath = ent.path().string();
            string fileName = ent.path().filename().string();
            string data = rfile(filepath);
            if (data.empty()) {
                continue;
            }

            string fileSha1 = compSHA1("blob " + to_string(data.size()) + '\0' + data);
            writeblobfunc(fileSha1, "blob " + to_string(data.size()) + '\0' + data);
            treedata << "100644 " << fileSha1 << " " << fileName << "\n";
        }
    }

    string treeHeader = "tree " + to_string(treedata.str().size()) +"\n";
    string fullTreeContent = treeHeader + treedata.str();

    string treeSha1 = compSHA1(fullTreeContent);
    writeblobfunc(treeSha1, fullTreeContent);
    return treeSha1;
}
void writetreeCommand() {
    string treeSha1 = writetreefunc();
    cout << "Tree SHA-1 Hash: " << treeSha1 << "\n";
}


void lstreefunc(int argc, char* argv[]) {
    if (argc < 3) {
        cout << "Correct command: ./mygit ls-tree [--name-only] <tree_sha>\n";
        return;
    }

    bool onlyname = false;
    string sha1;

    if (string(argv[2]) == "--name-only") {
        onlyname = true;
        if (argc < 4) {
            cout << "Correct command: ./mygit ls-tree [--name-only] <tree_sha>\n";
            return;
        }
        sha1 = argv[3];
    } else {
        sha1 = argv[2];
    }

    string dpath = ".mygit/objects/" + sha1.substr(0, 2);
    string fpath = dpath + "/" + sha1.substr(2);

    if (!exists(fpath)) {
        cout << "Error: Tree object not found.\n";
        return;
    }

    string compContent = rfile(fpath);
    if (compContent.empty()) {
        cout << "Error: Could not read compressed tree object.\n";
        return;
    }

    string totContent = decompdata(compContent);
    if (totContent.empty()) {
        cout << "Error: Decompression failed.\n";
        return;
    }

    size_t pos = 0;
    while (pos < totContent.size()) {
        size_t s1 = totContent.find(' ', pos);
        if (s1 == string::npos) break;
        string mode = totContent.substr(pos, s1 - pos);
        pos = s1 + 1;

        size_t s2 = totContent.find(' ', pos);
        if (s2 == string::npos) break;
        string entrySha1 = totContent.substr(pos, s2 - pos);
        pos = s2 + 1;

        size_t nline = totContent.find('\n', pos);
        if (nline == string::npos) break;
        string entryName = totContent.substr(pos, nline - pos);
        pos = nline + 1;

        if (onlyname) {
            cout << entryName;
            if (mode == "040000") {
                cout << "/"; 
            }
            cout << "\n";
        } else {
            if (mode == "040000") {
                cout << mode << " tree " << entrySha1 << " " << entryName << "/\n"; 
            } else {
                cout << mode << " blob " << entrySha1 << " " << entryName << "\n"; 
            }
        }
    }
}

bool isFileInIndex(const string& indfile, const string& sha1, const string& filename) {
    ifstream index(indfile);
    string line;
    while (getline(index, line)) {
        stringstream ss(line);
        string storedSha1, storedfname;
        ss >> storedSha1 >> storedfname;
        if (storedfname == filename && storedSha1 == sha1) {
            return true; 
        }
    }
    return false;
}

void addFiles(const string& directory = ".") {
    string indfile = ".mygit/index";
    ofstream index(indfile, ios::app);

    if (!index.is_open()) {
        cout << "Error: Failed to open index file for writing.\n";
        return;
    }

    for (const auto& ent : recursive_directory_iterator(directory)) {
        if (ent.path().string().find(".mygit") != string::npos) {
            continue;
        }

        if (ent.is_directory()) {
            continue; 
        }

        string filepath = ent.path().string();
        string fileName = ent.path().filename().string();
        string data = rfile(filepath);

        if (data.empty()) {
            continue; 
        }

        string sha1 = compSHA1("blob " + to_string(data.size()) + '\0' + data);

        if (isFileInIndex(indfile, sha1, filepath)) {
            cout << "File " << filepath << " is already staged with no changes.\n";
            continue; 
        }

        writeblobfunc(sha1, "blob " + to_string(data.size()) + '\0' + data);

        index << sha1 << " " << filepath << "\n";
        cout << "Staged " << filepath << " with SHA-1: " << sha1 << "\n";
    }

    index.close();
}

void addcmdfunc(int argc, char* argv[]) {
    if (argc < 3) {
        cout << "Correct command: ./mygit add <file1> <file2> ...\n";
        return;
    }

    if (string(argv[2]) == ".") {
        addFiles(".");
    } else {
        for (int i = 2; i < argc; ++i) {
            string fpath = argv[i];
            if (is_directory(fpath)) {
                addFiles(fpath);
            } else if (is_regular_file(fpath)) {
                string indexFile = ".mygit/index";
                ofstream index(indexFile, ios::app);
                if (!index.is_open()) {
                    cout << "Error: Failed to open index file for writing.\n";
                    return;
                }

                string content = rfile(fpath);
                if (content.empty()) continue;

                string sha1 = compSHA1("blob " + to_string(content.size()) + '\0' + content);

                if (!isFileInIndex(indexFile, sha1, fpath)) {
                    writeblobfunc(sha1, "blob " + to_string(content.size()) + '\0' + content);
                    index << sha1 << " " << fpath << "\n";
                    cout << "Staged " << fpath << " with SHA-1: " << sha1 << "\n";
                } else {
                    cout << "File " << fpath << " is already staged with no changes.\n";
                }
                index.close();
            } else {
                cout << "Error: " << fpath << " does not exist or is not a regular file.\n";
            }
        }
    }
}

string hashcommitmessagefunc(const string& message) {
    return compSHA1(message);
}

void commitfolderstore(const string& commhash) {
    string commitfolder = ".mygit/objects/" + commhash;
    create_directory(commitfolder);

    string indexPath = ".mygit/index";
    ifstream indfile(indexPath);
    if (!indfile.is_open()) {
        cout << "Error: Failed to open index file.\n";
        return;
    }

    ofstream pathsFile(commitfolder + "/files.txt");
    string line;
    while (getline(indfile, line)) {
        stringstream ss(line);
        string sha1, filepath;
        ss >> sha1 >> filepath;

        if (!filepath.empty()) {
            pathsFile << filepath << "\n";
        }
    }

    indfile.close();
    pathsFile.close();

    ofstream clearIndex(indexPath, ios::trunc);
    clearIndex.close();
    cout << "Stored file paths in commit folder: " << commitfolder << "\n";
}

void commitcmdfunc(int argc, char* argv[]) {
    string commitmsg;

    if (argc == 4 && string(argv[2]) == "-m") {
        commitmsg = argv[3];
    } else if (argc == 2) {
        commitmsg = "No commit message";
    } else {
        cout << "Correct command: ./mygit commit -m \"Commit message\"\n";
        return;
    }

    string commhash = hashcommitmessagefunc(commitmsg);

    commitfolderstore(commhash);

    cout << "Committed changes with message hash: " << commhash << "\n";
}
void logcmdfunc() {
    string objectsPath = ".mygit/objects";
    if (!exists(objectsPath) || !is_directory(objectsPath)) {
        cout << "Error: No commits found in .mygit/objects.\n";
        return;
    }

    vector<string> commitFolders;
    for (const auto& ent : directory_iterator(objectsPath)) {
        if (is_directory(ent) && ent.path().filename().string().length() > 2) {
            commitFolders.push_back(ent.path().filename().string());
        }
    }

    sort(commitFolders.rbegin(), commitFolders.rend());

    if (commitFolders.empty()) {
        cout << "Error: No commits found.\n";
        return;
    }

    for (const string& commhash : commitFolders) {
        string cfp = objectsPath + "/" + commhash;

        cout << "Commit ID: " << commhash << "\n";

        string filesPath = cfp + "/files.txt";
        ifstream filesFile(filesPath);
        if (!filesFile.is_open()) {
            cout << "Error: Could not open files.txt for commit " << commhash << "\n";
            continue;
        }

        cout << "Files:\n";
        string filepath;
        while (getline(filesFile, filepath)) {
            cout << "  - " << filepath << "\n";
        }
        filesFile.close();

        string metadataPath = cfp + "/metadata.txt";
        ifstream metadataFile(metadataPath);
        string committer;
        if (metadataFile.is_open() && getline(metadataFile, committer)) {
            cout << "Committer: " << committer << "\n";
        } else {
            cout << "Committer: Raghu\n";
        }
        metadataFile.close();

        cout << "***********************************\n";
    }
}

void restorefiles(const string& commhash, const string& outputDir) {
    string commitfolder = ".mygit/objects/" + commhash;
    if (!exists(commitfolder)) {
        cout << "Error: Commit folder not found.\n";
        return;
    }

    ifstream pathsFile(commitfolder + "/files.txt");
    if (!pathsFile.is_open()) {
        cout << "Error: Failed to open paths file in commit folder.\n";
        return;
    }

    string filepath;
    while (getline(pathsFile, filepath)) {
        ifstream srcFile(filepath, ios::binary);
        if (!srcFile.is_open()) {
            cout << "Error: Could not open source file " << filepath << "\n";
            continue;
        }

        path destPath = outputDir / relative(path(filepath));
        create_directories(destPath.parent_path());  // Ensure directory structure exists

        ofstream destFile(destPath, ios::binary);
        if (!destFile.is_open()) {
            cout << "Error: Could not create destination file " << destPath << "\n";
            srcFile.close();
            continue;
        }

        destFile << srcFile.rdbuf();
        srcFile.close();
        destFile.close();
        cout << "Restored " << filepath << " to " << destPath << "\n";
    }

    pathsFile.close();
}

void checkoutcmdfunc(int argc, char* argv[]) {
    if (argc != 3) {
        cout << "Correct command: ./mygit checkout <commit_hash>\n";
        return;
    }

    string commhash = argv[2];
    string outputDir = "checkout_" + commhash;
    create_directory(outputDir);

    restorefiles(commhash, outputDir);
    cout << "Checked out commit " << commhash << " to directory: " << outputDir << "\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        cout << "Correct command: ./mygit <command>\n";
        return 1;
    }

    string cmd = argv[1];

    if (cmd == "init") {
        initializerepo();
    } 
    else if (cmd == "hash-object") {
        hashobjfunc(argc, argv);
    } 
    else if (cmd == "cat-file") {
        catfilefunc(argc, argv);
    } 
    else if (cmd == "write-tree") {
        writetreeCommand();
    } 
    else if (cmd == "ls-tree") {
        lstreefunc(argc, argv);
    } 
    else if (cmd == "add") {
        addcmdfunc(argc, argv);
    } 
    else if (cmd == "commit") {
        commitcmdfunc(argc, argv);
    }
    else if (cmd == "log") {
        logcmdfunc();
    }
    else if (cmd == "checkout") {
        checkoutcmdfunc(argc, argv);
    } 
    else {
        cout << "give correct command: " << cmd << "\n";
        return 1;
    }

    return 0;
}
