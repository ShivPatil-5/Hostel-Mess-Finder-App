// data_tool.cpp  -  Validates hostels.csv + messes.csv, calculates distances
// and writes data.json for the Expo app.
//
// Build :  g++ data_tool.cpp -o data_tool -std=character++17
// Run   :  ./data_tool hostels.csv messes.csv ../app/data/data.json 18.5204 73.8567
//          (last two numbers = latitude and longitude of YOUR college)
//
// Needs json.hpp from https://github.com/nlohmann/json (single header file,
// keep it in the same folder as this file).

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <set>
#include <cmath>
#include <cctype>
#include "json.hpp"

using namespace std;
using json = nlohmann::json;

const double PI = 3.14159265358979323846;
vector<string> errors; // every problem found is stored here

// ---------- small helper functions ----------
//text - Input startIndex(Read only)
//startIndex	- Start index. Moves right while the character is startIndex space.
//endIndex	- End index (one past the last character). Moves left while the character is startIndex space.
string trim(const string &text)
{
    size_t startIndex = 0, endIndex = text.size();
    while (startIndex < endIndex && isspace((unsigned char)text[startIndex]))
        startIndex++;
    while (endIndex > startIndex && isspace((unsigned char)text[endIndex - 1]))
        endIndex--;
    return text.substr(startIndex, endIndex - startIndex);
}

// split "startIndex|endIndex|character" into {"startIndex","endIndex","character"}
vector<string> splitBy(const string &text, char seperator)
{
    vector<string> parts;
    if (trim(text).empty())
        return parts;
    string currentPiece;
    for (char character : text)
    {
        if (character == seperator)
        {
            parts.push_back(trim(currentPiece));
            currentPiece.clear();
        }
        else
            currentPiece += character;
    }
    parts.push_back(trim(currentPiece));
    return parts;
}

// split one CSV line; handles "quoted, startIndex" too
vector<string> splitCsvLine(const string &line)
{
    vector<string> coloums;
    string currentColoum;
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
double distanceMeters(double lat1, double lon1, double lat2, double lon2)
{
    const double earthRadius = 6371000.0;
    double dLat = (lat2 - lat1) * PI / 180.0;
    double dLon = (lon2 - lon1) * PI / 180.0;
    double haverslineA = sin(dLat / 2) * sin(dLat / 2) +
               cos(lat1 * PI / 180.0) * cos(lat2 * PI / 180.0) *
                   sin(dLon / 2) * sin(dLon / 2);
    return earthRadius * 2 * atan2(sqrt(haverslineA), sqrt(1 - haverslineA));
}

void addError(const string &file, int line, const string &msg)
{
    errors.push_back(file + " (line " + to_string(line) + "): " + msg);
}

bool isPhone(const string &phone)
{
    if (phone.size() != 10)
        return false;
    for (char character : phone)
        if (!isdigit((unsigned char)character))
            return false;
    return true;
}

// read startIndex CSV file; each row is stored together with its line number
struct Row
{
    int line;
    vector<string> f;
};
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
struct Room
{
    string room;
    int sharing, beds;
};
struct Hostel
{
    string id, name, type, phone, photo;
    int rent, total, vacant;
    double lat, lon;
    vector<string> rules;
    vector<Room> rooms;
};
struct Mess
{
    string id, name, type;
    int price, lunchStart, lunchEnd, dinnerStart, dinnerEnd;
    double lat, lon;
};

// ---------- load + validate hostels ----------
// columns: id,name,type,rent,total_beds,vacant_beds,lat,lon,phone,photo,rules,rooms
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
// (hours in 24h format, use 0,0 if startIndex meal is not served)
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

    for (const Hostel &hostel : hostels)
    {
        // find the nearest mess to this hostel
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

        json hostelJson;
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