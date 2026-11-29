// data_tool.cpp  -  Validates hostels.csv + messes.csv, calculates distances
// and writes data.json for the Expo app.
//
// Build :  g++ data_tool.cpp -o data_tool -std=c++17
// Run   :  ./data_tool hostels.csv messes.csv ../app/data/data.json 18.5204 73.8567
//          (last two numbers = latitude and longitude of YOUR college)
//
// Needs json.hpp from https://github.com/nlohmann/json (single header file,
// keep it in the same folder as this file).

// =====================================================================
//  OVERVIEW  (read this first)
// =====================================================================
//  PURPOSE
//    This is the "backend" of the Hostel & Mess Finder app. It is a
//    command-line tool that prepares the data shown in the mobile app.
//
//  WHAT IT DOES (in order)
//    1. READS    hostels.csv and messes.csv (spreadsheets that people edit).
//    2. VALIDATES every row (phone has 10 digits, rent is sensible, vacant
//                beds <= total beds, meal times make sense, ...).
//    3. CALCULATES distances from GPS coordinates:
//                - hostel -> college, mess -> college
//                - hostel -> its nearest mess
//    4. WRITES   data.json, which the Expo (React Native) app imports.
//
//  IMPORTANT RULE
//    If even ONE error is found, nothing is written. The app therefore
//    never receives invalid data. All errors are printed together, with
//    file name and line number, so they can be fixed in one go.
//
//  INPUT FORMATS (columns, in order)
//    hostels.csv (12): id,name,type,rent,total_beds,vacant_beds,lat,lon,
//                      phone,photo,rules,rooms
//        rules  = several texts separated by |      e.g. No smoking|Gate 10 PM
//        rooms  = room:sharing:beds_needed, separated by |   e.g. 204:3:1|108:2:1
//    messes.csv  (10): id,name,type,monthly_price,lat,lon,lunch_start,
//                      lunch_end,dinner_start,dinner_end
//        hours are in 24h format; use 0,0 when that meal is not served.
//
//  OUTPUT
//    data.json = { "hostels": [ ... ], "messes": [ ... ] }
//
//  EXIT CODES
//    0 = success, data.json written.   1 = failure (nothing written).
//
//  STRUCTURE OF THIS FILE (top to bottom)
//    - small helper functions: trim, splitBy, splitCsvLine, toInt,
//      toDouble, distanceMeters, addError, isPhone
//    - readCsv()      reads any CSV file into rows
//    - structs        Room, Hostel, Mess (how data is held in memory)
//    - loadHostels()  and loadMesses()   read + validate each file
//    - main()         ties everything together and writes data.json
//
//  NOTE ON COMPILING
//    The comment above says -std=c++17, but this code also compiles with
//    -std=c++14 (useful with old MinGW compilers).
// =====================================================================
// ---- standard libraries ----
// iostream: cout (normal messages) and cerr (error messages)

#include <iostream>
// fstream: reading and writing files (ifstream / ofstream)
#include <fstream>
// string: text
#include <string>
// vector: resizable list, used for rows, rules, rooms, hostels, messes
#include <vector>
// set: collection of unique values, used to detect duplicate ids
#include <set>
// cmath: sin, cos, sqrt, atan2, round (for the distance formula)
#include <cmath>
// cctype: isspace, isdigit (character checks)
#include <cctype>
// json.hpp: third-party nlohmann/json library (single header file) used to build data.json
#include "json.hpp"

using namespace std;
using json = nlohmann::json;

const double PI = 3.14159265358979323846;
vector<string> errors; // every problem found is stored here

// ---------- small helper functions ----------
// trim: removes spaces/tabs/newlines from BOTH ends of a text.
//   Why: people leave stray spaces in Excel, e.g. "Boys " or " 5500",
//        which would otherwise fail the checks.
//   Example: trim("  hi  ") returns "hi"
//   Used by: splitBy, splitCsvLine, readCsv
string trim(const string &text)
{
    size_t startIndex = 0, endIndex = text.size();
    // move the start forward while the character is a space
    // ((unsigned char) cast is needed because isspace() misbehaves on negative values)
    while (startIndex < endIndex && isspace((unsigned char)text[startIndex]))
        startIndex++;
    // move the end backward while the character before it is a space
    while (endIndex > startIndex && isspace((unsigned char)text[endIndex - 1]))
        endIndex--;
    return text.substr(startIndex, endIndex - startIndex);
}

// split "a|b|c" into {"a","b","c"}
//   s   = the text to cut,  sep = the separator character ('|' or ':')
//   Returns the pieces (each trimmed). An empty text gives an EMPTY list,
//   so a hostel with no rules/rooms really has zero of them.
//   Examples: splitBy("204:3:1", ':') -> {"204","3","1"}
//   Used by: loadHostels (rules with |, rooms with |, each room with :)
vector<string> splitBy(const string &text, char seperator)
{
    vector<string> parts;
    if (trim(text).empty())
        return parts;
    string currentPiece;
    // look at every character of the text, one at a time
    for (char character : text)
    {
        // separator found: the current piece is complete, save it and start a new one
        if (character == seperator)
        {
            parts.push_back(trim(currentPiece));
            currentPiece.clear();
        }
        else
            currentPiece += character;
    }
    // the last piece has no separator after it, so save it here
    parts.push_back(trim(currentPiece));
    return parts;
}

// split one CSV line; handles "quoted, text" too
//   s = one line of the CSV file. Returns its columns, in order.
//   Why not simply split at every comma? A quoted field such as "Hall, Pune"
//   contains a comma that must NOT split the column. This function keeps
//   track of whether we are inside quotes (a small "state machine").
//   Used by: readCsv
vector<string> splitCsvLine(const string &line)
{
    vector<string> coloums;
    string currentColoum;
    // true while we are between double quotes; commas are then ordinary text
    bool inQuotes = false;
    for (size_t position = 0; position < line.size(); position++)
    {
        char character = line[position];
        if (inQuotes)
        {
            if (character == '"')
            {
                if (position + 1 < line.size() && line[position + 1] == '"')
                {
                    currentColoum += '"';
                    position++;
                }
                else
                    inQuotes = false;
            }
            else
                currentColoum += character;
        }
        else
        {
            if (character == '"')
                inQuotes = true;
            else if (character == ',')
            {
                coloums.push_back(trim(currentColoum));
                currentColoum.clear();
            }
            else if (character != '\r')
                currentColoum += character;
        }
    }
    coloums.push_back(trim(currentColoum));
    return coloums;
}

// toInt: safely converts text to a whole number.
//   s   = the text, e.g. "5500"
//   out = a REFERENCE: the converted number is written back into the
//         caller's variable
//   Returns true if the WHOLE text was a valid number, otherwise false.
//   Rejected: "", "abc", "12abc", "5500.5"
//   Typical use:  if (!toInt(text, rent) || rent < 500) { ...error... }
bool toInt(const string &text, int &result)
{
    try
    {
        size_t charsUsed;
        result = stoi(text, &charsUsed);
        return charsUsed == text.size();
    }
    catch (...)
    {
        return false;
    }
}

// toDouble: same as toInt, but for decimal numbers (used for latitude/longitude).
bool toDouble(const string &text, double &result)
{
    try
    {
        size_t charsUsed;
        result = stod(text, &charsUsed);
        return charsUsed == text.size();
    }
    catch (...)
    {
        return false;
    }
}

// distance between two GPS points in metres (Haversine formula)
//   Inputs : latitude/longitude of point 1 and point 2, in degrees.
//   Returns: straight-line ("as the crow flies") distance in METRES.
//   Why Haversine and not Pythagoras? The Earth is a sphere, so a flat
//   formula gives wrong results for GPS coordinates.
//   Used by: main (hostel->mess, hostel->college, mess->college))
double distanceMeters(double lat1, double lon1, double lat2, double lon2)
{
    const double earthRadius = 6371000.0;
    // differences in latitude and longitude, converted from degrees to radians
    // (sin/cos in C++ work with radians)
    double dLat = (lat2 - lat1) * PI / 180.0;
    double dLon = (lon2 - lon1) * PI / 180.0;
    double haverslineA = sin(dLat / 2) * sin(dLat / 2) +
               cos(lat1 * PI / 180.0) * cos(lat2 * PI / 180.0) *
                   sin(dLon / 2) * sin(dLon / 2);
    return earthRadius * 2 * atan2(sqrt(haverslineA), sqrt(1 - haverslineA));
}

// addError: records one problem in the global errors list.
//   file = which file, line = which line of that file, msg = what is wrong.
//   Produces e.g.  "hostels.csv (line 2): phone must be exactly 10 digits"
//   Why a list? The tool keeps going after a problem so the user sees ALL
//   problems at once instead of fixing them one by one.
void addError(const string &file, int line, const string &msg)
{
    errors.push_back(file + " (line " + to_string(line) + "): " + msg);
}

// isPhone: true if the text is exactly 10 characters and all are digits.
//   Used by: loadHostels (phone column)
bool isPhone(const string &phone)
{
    // wrong length -> not a valid phone number
    if (phone.size() != 10)
        return false;
    // every character must be a digit 0-9
    for (char character : phone)
        if (!isdigit((unsigned char)character))
            return false;
    return true;
}

// read a CSV file; each row is stored together with its line number
//   Row = one data line of a CSV file.
//     line = its line number in the file (so errors can say "line 5")
//     f    = its columns (fields): f[0] is the first column, f[1] the second...
struct Row
{
    int line;
    vector<string> f;
};

// readCsv: reads a whole CSV file and returns its data rows.
//   path    = file name, e.g. "hostels.csv"
//   columns = how many columns every row must have (12 for hostels, 10 for messes)
//   Rows with the wrong number of columns are reported as errors and skipped.
//   Why check the column count here? Later code reads r.f[11]; with too few
//   columns that would read outside the list and crash.
//   Used by: loadHostels, loadMesses
vector<Row> readCsv(const string &path, size_t columns)
{
    vector<Row> rows;
    ifstream fileStream(path);
    if (!fileStream)
    {
        errors.push_back("Cannot open file: " + path);
        return rows;
    }
    string currentLine;
    int lineNo = 0;
    // the first line holds column names, not data, so read it and ignore it
    getline(fileStream, currentLine); // skip the header line
    lineNo++;
    while (getline(fileStream, currentLine))
    {
        lineNo++;
        if (trim(currentLine).empty())
            continue;
        vector<string> fields = splitCsvLine(currentLine);
        if (fields.size() != columns)
        {
            addError(path, lineNo, "expected " + to_string(columns) + " columns but found " + to_string(fields.size()));
            continue;
        }
        rows.push_back({lineNo, fields});
    }
    return rows;
}

// ---------- data types ----------
//   Room = one room that is LOOKING FOR A ROOMMATE.
//     room    = room number (text, e.g. "204")
//     sharing = how many students share the room (2 = double, 3 = triple)
//     beds    = how many beds are still free in it
struct Room
{
    string room;
    int sharing, beds;
};

//   Hostel = one hostel exactly as read from hostels.csv (validated).
//     id, name, type  : unique id, display name, "Boys" or "Girls"
//     phone, photo    : owner's 10-digit number; photo file name (may be empty)
//     rent            : rupees per month
//     total, vacant   : total beds, currently vacant beds
//     lat, lon        : GPS location
//     rules           : list of rule texts
//     rooms           : list of rooms looking for a roommate
struct Hostel
{
    string id, name, type, phone, photo;
    int rent, total, vacant;
    double lat, lon;
    vector<string> rules;
    vector<Room> rooms;
};

//   Mess = one mess (food service) as read from messes.csv (validated).
//     id, name, type  : unique id, display name, "Veg" / "Non-veg" / "Both"
//     price           : rupees per month
//     lunchStart..dinnerEnd : hours in 24h format, 0 and 0 = meal not served
//     lat, lon        : GPS location
struct Mess
{
    string id, name, type;
    int price, lunchStart, lunchEnd, dinnerStart, dinnerEnd;
    double lat, lon;
};

// ---------- load + validate hostels ----------
// columns: id,name,type,rent,total_beds,vacant_beds,lat,lon,phone,photo,rules,rooms
//   Reads hostels.csv, checks every field and returns only VALID hostels.
//   Method: a flag "ok" starts as true; every failed check records an error
//   and sets ok to false. Checks do NOT stop at the first problem, so one
//   row can report several errors. Only rows that stay ok are kept.
vector<Hostel> loadHostels(const string &path)
{
    vector<Hostel> list;
    set<string> ids;
    for (const Row &row : readCsv(path, 12))
    {
        Hostel hostel;
        int lineNumber = row.line;
        bool isValid = true;
        hostel.id = row.f[0];
        hostel.name = row.f[1];
        hostel.type = row.f[2];
        hostel.phone = row.f[8];
        hostel.photo = row.f[9];

        // ---- validation checks ----
        // id: must exist and must be unique
        if (hostel.id.empty())
        {
            addError(path, lineNumber, "id is empty");
            isValid = false;
        }
        else if (ids.count(hostel.id))
        {
            addError(path, lineNumber, "duplicate id " + hostel.id);
            isValid = false;
        }
        ids.insert(hostel.id);
        if (hostel.name.empty())
        {
            addError(path, lineNumber, "name is empty");
            isValid = false;
        }
        if (hostel.type != "Boys" && hostel.type != "Girls")
        {
            addError(path, lineNumber, "type must be Boys or Girls");
            isValid = false;
        }
        if (!toInt(row.f[3], hostel.rent) || hostel.rent < 500 || hostel.rent > 100000)
        {
            addError(path, lineNumber, "rent must be startIndex number between 500 and 100000");
            isValid = false;
        }
        if (!toInt(row.f[4], hostel.total) || hostel.total < 1)
        {
            addError(path, lineNumber, "total_beds must be 1 or more");
            isValid = false;
        }
        if (!toInt(row.f[5], hostel.vacant) || hostel.vacant < 0)
        {
            addError(path, lineNumber, "vacant_beds must be 0 or more");
            isValid = false;
        }
        else if (isValid && hostel.vacant > hostel.total)
        {
            addError(path, lineNumber, "vacant_beds is more than total_beds");
            isValid = false;
        }
        if (!toDouble(row.f[6], hostel.lat) || hostel.lat < -90 || hostel.lat > 90)
        {
            addError(path, lineNumber, "lat is invalid");
            isValid = false;
        }
        if (!toDouble(row.f[7], hostel.lon) || hostel.lon < -180 || hostel.lon > 180)
        {
            addError(path, lineNumber, "lon is invalid");
            isValid = false;
        }
        if (!isPhone(hostel.phone))
        {
            addError(path, lineNumber, "phone must be exactly 10 digits");
            isValid = false;
        }

        hostel.rules = splitBy(row.f[10], '|');
        // rooms look like  204:3:1|108:2:1   (room : sharing : beds needed)
        int bedsNeeded = 0;
        for (const string &roomText : splitBy(row.f[11], '|'))
        {
            vector<string> roomParts = splitBy(roomText, ':');
            Room roomEntry;
            if (roomParts.size() != 3 || !toInt(roomParts[1], roomEntry.sharing) || !toInt(roomParts[2], roomEntry.beds) ||
                roomEntry.sharing < 1 || roomEntry.beds < 1 || roomEntry.beds > roomEntry.sharing)
            {
                addError(path, lineNumber, "bad room entry '" + roomText + "' (use room:sharing:beds)");
                isValid = false;
                continue;
            }
            roomEntry.room = roomParts[0];
            bedsNeeded += roomEntry.beds;
            hostel.rooms.push_back(roomEntry);
        }
        if (isValid && bedsNeeded > hostel.vacant)
        {
            addError(path, lineNumber, "roommate beds are more than vacant_beds");
            isValid = false;
        }
        if (isValid)
            list.push_back(hostel);
    }
    return list;
}

// ---------- load + validate messes ----------
// columns: id,name,type,monthly_price,lat,lon,lunch_start,lunch_end,dinner_start,dinner_end
// (hours in 24h format, use 0,0 if a meal is not served)
//   Reads messes.csv, checks every field and returns only VALID messes.
//   Works exactly like loadHostels (ok flag, all errors collected).
//   Meal convention: hours 0,0 mean "this meal is not served".
vector<Mess> loadMesses(const string &path)
{
    vector<Mess> list;
    set<string> ids;
    for (const Row &row : readCsv(path, 10))
    {
        Mess mess;
        int lineNumber = row.line;
        bool isValid = true;
        mess.id = row.f[0];
        mess.name = row.f[1];
        mess.type = row.f[2];

        if (mess.id.empty())
        {
            addError(path, lineNumber, "id is empty");
            isValid = false;
        }
        else if (ids.count(mess.id))
        {
            addError(path, lineNumber, "duplicate id " + mess.id);
            isValid = false;
        }
        ids.insert(mess.id);
        if (mess.name.empty())
        {
            addError(path, lineNumber, "name is empty");
            isValid = false;
        }
        if (mess.type != "Veg" && mess.type != "Non-veg" && mess.type != "Both")
        {
            addError(path, lineNumber, "type must be Veg, Non-veg or Both");
            isValid = false;
        }
        if (!toInt(row.f[3], mess.price) || mess.price < 500 || mess.price > 20000)
        {
            addError(path, lineNumber, "monthly_price must be between 500 and 20000");
            isValid = false;
        }
        if (!toDouble(row.f[4], mess.lat) || mess.lat < -90 || mess.lat > 90)
        {
            addError(path, lineNumber, "lat is invalid");
            isValid = false;
        }
        if (!toDouble(row.f[5], mess.lon) || mess.lon < -180 || mess.lon > 180)
        {
            addError(path, lineNumber, "lon is invalid");
            isValid = false;
        }

        int mealHours[4];
        bool timesOk = true;
        for (int hourIndex = 0; hourIndex < 4; hourIndex++)
            if (!toInt(row.f[6 + hourIndex], mealHours[hourIndex]) || mealHours[hourIndex] < 0 || mealHours[hourIndex] > 24)
                timesOk = false;
        if (!timesOk)
        {
            addError(path, lineNumber, "meal times must be hours between 0 and 24");
            isValid = false;
        }
        else
        {
            mess.lunchStart = mealHours[0];
            mess.lunchEnd = mealHours[1];
            mess.dinnerStart = mealHours[2];
            mess.dinnerEnd = mealHours[3];
            bool lunch = !(mealHours[0] == 0 && mealHours[1] == 0), dinner = !(mealHours[2] == 0 && mealHours[3] == 0);
            if (!lunch && !dinner)
            {
                addError(path, lineNumber, "mess must serve lunch or dinner");
                isValid = false;
            }
            if (lunch && mealHours[0] >= mealHours[1])
            {
                addError(path, lineNumber, "lunch_start must be before lunch_end");
                isValid = false;
            }
            if (dinner && mealHours[2] >= mealHours[3])
            {
                addError(path, lineNumber, "dinner_start must be before dinner_end");
                isValid = false;
            }
        }
        if (isValid)
            list.push_back(mess);
    }
    return list;
}

// ---------- main ----------
//   Program entry point: runs the whole job from start to finish.
//   Command line:
//     data_tool <hostels.csv> <messes.csv> <output.json> <college lat> <college lon>
//   argc = number of arguments, argv = the arguments as text
//   (argv[0] is the program name itself).
//   Example: data_tool hostels.csv messes.csv ../app/data/data.json 18.5204 73.8567
int main(int argc, char *argv[])
{
    string hostelFile = argc > 1 ? argv[1] : "hostels.csv";
    string messFile = argc > 2 ? argv[2] : "messes.csv";
    string outFile = argc > 3 ? argv[3] : "data.json";
    double collegeLat = 18.5204, collegeLon = 73.8567; // placeholder: change to your college
    if (argc > 5)
    {
        if (!toDouble(argv[4], collegeLat) || !toDouble(argv[5], collegeLon))
        {
            cerr << "College latitude/longitude must be numbers.\n";
            return 1;
        }
    }

    vector<Hostel> hostels = loadHostels(hostelFile);
    vector<Mess> messes = loadMesses(messFile);

    if (!errors.empty())
    {
        cerr << "Found " << errors.size() << " problem(text). data.json NOT written:\n";
        for (const string &errorMessage : errors)
            cerr << "  - " << errorMessage << "\n";
        return 1;
    }
    if (messes.empty())
    {
        cerr << "No messes found.\n";
        return 1;
    }

    json root;
    json hostelArray = json::array();
    json messArray = json::array();

     // ---- one JSON entry per hostel ----
    for (const Hostel &hostel : hostels)
    {
        // find the nearest mess to this hostel
        // best = index of the nearest mess found so far; bestDist = its distance in metres
        // (start by assuming mess number 0 is the nearest)
        int best = 0;
        double bestDist = distanceMeters(hostel.lat, hostel.lon, messes[0].lat, messes[0].lon);
        for (size_t messIndex = 1; messIndex < messes.size(); messIndex++)
        {
            double distance = distanceMeters(hostel.lat, hostel.lon, messes[messIndex].lat, messes[messIndex].lon);
            if (distance < bestDist)
            {
                bestDist = distance;
                best = (int)messIndex;
            }
        }
        double fromCollege = distanceMeters(hostel.lat, hostel.lon, collegeLat, collegeLon);

        // item = the JSON object for this hostel (the keys below are what the app reads)
        json hostelJson;
        // copy the stored fields. Keys use camelCase (totalBeds) because the app is JavaScript.
        
        hostelJson["id"] = hostel.id;
        hostelJson["name"] = hostel.name;
        hostelJson["type"] = hostel.type;
        hostelJson["rent"] = hostel.rent;
        hostelJson["totalBeds"] = hostel.total;
        hostelJson["vacantBeds"] = hostel.vacant;
        hostelJson["distanceKm"] = round(fromCollege / 100.0) / 10.0; // 1 decimal
        hostelJson["phone"] = hostel.phone;
        hostelJson["photo"] = hostel.photo;
        hostelJson["nearestMessName"] = messes[best].name;
        hostelJson["nearestMessM"] = (int)round(bestDist);
        json rules = json::array();
        //r - rules
        for (const string &r : hostel.rules)
            rules.push_back(r);
        hostelJson["rules"] = rules;
        json rooms = json::array();
        for (const Room &roomEntry : hostel.rooms)
        {
            json roomJson;
            roomJson["room"] = roomEntry.room;
            roomJson["sharing"] = roomEntry.sharing;
            roomJson["beds"] = roomEntry.beds;
            rooms.push_back(roomJson);
        }
        hostelJson["rooms"] = rooms;
        hostelArray.push_back(hostelJson);
    }

    for (const Mess &mess : messes)
    {
        json item;
        item["id"] = mess.id;
        item["name"] = mess.name;
        item["type"] = mess.type;
        item["monthlyPrice"] = mess.price;
        item["distanceM"] = (int)round(distanceMeters(mess.lat, mess.lon, collegeLat, collegeLon));
        item["lunchStart"] = mess.lunchStart;
        item["lunchEnd"] = mess.lunchEnd;
        item["dinnerStart"] = mess.dinnerStart;
        item["dinnerEnd"] = mess.dinnerEnd;
        messArray.push_back(item);
    }

    root["hostels"] = hostelArray;
    root["messes"] = messArray;

    ofstream file(outFile);
    if (!file)
    {
        cerr << "Cannot write " << outFile << "\n";
        return 1;
    }
    file << root.dump(2);
    cout << "Done! " << hostels.size() << " hostels and " << messes.size()
         << " messes written to " << outFile << "\n";
    return 0;
}